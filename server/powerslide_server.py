#!/usr/bin/env python3
"""A dedicated server for Powerslide Remake: lobby, rooms and races, with a room of its own that is always open.

    python3 powerslide_server.py [server.ini]

It speaks MultiSlider 0.8, the PC version's protocol (multislider/server on the master branch is the original, in
Scala), so the PC version joins by typing this machine's address. Python 3.7 or later, nothing to install.

Ports, all in server.ini: TCP and UDP 8800 (lobby), UDP 8700 (races), TCP 8080 (a page showing who is on).

What differs from the original server:
 - The house room: the server is its host, picks the tracks in turn and starts when the players are ready.
 - Messages to a client are sent a little apart. The PC client takes whatever one read gives it for one message.
 - It sends a sign of life every 2 seconds, not 20: clients drop out after 10 seconds without one, as while loading.
 - Consoles get each car's place as soon as it comes, rather than all of them when they send their own.
 - A race starts without a player who never got ready for it, and a lost connection leaves the race at once.
 - Names, sizes and rates are limited, as it may face the internet. What a player sends to others is read, checked and
   written anew, so nobody's game gets to see anything but proper messages.
 - Players can be sent away or blocked:  sudo powerslide  on the machine that it runs on.
"""
import asyncio
import codecs
import configparser
import html
import ipaddress
import json
import logging
import math
import os
import random
import socket
import struct
import sys
import time
from collections import deque

LOG = logging.getLogger('powerslide')
VERSION = '1.8'
EJECTED, JOINED, LEFT, NEW_HOST, CLOSED_BY_HOST = 1, 2, 4, 8, 16
REGULAR, RACE_TIME, RACE_TIME_AI, CHEATS = range(4)  # MultiplayerLobbyDataType
MAX_MESSAGE = 32 * 1024
WRONG = (ValueError, KeyError, TypeError, AttributeError, IndexError, OverflowError, RecursionError)  # what rubbish from outside may lead to
GAP = 0.05  # seconds between messages to one client
GAP_ANSWER = 0.35  # after an answer that the PC client waits for, as it looks only ten times a second
GAP_LOADING = 10  # after the start of a race, while the PC client loads the track and does not look at all

TRACKS = {'desert track': 'Sandblaster', 'speedway track': 'Speedway', 'dam': 'The Dam', 'mountain forest track': "Devil's Elbow",
          'mineshaft': 'Mineshafted', 'alpine track': 'The Freezer', 'city track': 'Urban Brawl', 'nutopia track': 'Nutopia'}

DRIVERS = ('frantic cyber radiation zig zag beryl stig dodgy pepper colonel furnace pablo dwayne massie jean hemp hardy bill upjohn '
           'bendito marl yukio bimbeau miki rosie cinnamon crayz mad max driverx chuck punch').split()
# Who races at which difficulty, as in the game itself.
LEVELS = {'novice': (0, (8, 20, 10, 9, 14, 15, 2, 21, 22, 1, 0, 7)), 'advanced': (1, (16, 5, 3, 11, 24, 18, 4, 17, 23, 12, 8, 20)),
          'expert': (2, (29, 26, 6, 13, 27, 25, 28, 19, 30, 31, 16, 5)), 'insane': (3, (29, 26, 6, 13, 27, 25, 28, 19, 30, 31, 16, 5))}

# Each driver's car, for the program of 1998, which lets them be mixed.
CARS = {driver: car for car, drivers in {
    'feral max': 'frantic radiation beryl zig zag cyber stig',
    'mustang': 'dodgy furnace dwayne pepper massie pablo colonel',
    'exotic': 'hemp hardy upjohn bill jean bendito',
    'orc': 'marl miki yukio bimbeau rosie cinnamon',
    'skeeto': 'crayz mad max',
    'pickup': 'chuck punch driverx',
    'supercar': 'mach armadillo alter komodo panther volt razer argon',
}.items() for driver in drivers.split()}
DEFAULTS = {
    'name': 'Powerslide Server', 'address': '0.0.0.0', 'lobby_port': '8800', 'race_port': '8700', 'page_port': '8080',
    'max_players': '64', 'max_rooms': '32',
    'finish_within': '120', 'house_room': 'yes', 'tracks': ', '.join(TRACKS), 'laps': '3', 'needed': '2', 'bots': '8', 'bot_level': 'novice', 'house_rooms': '6', 'original_rooms': 'no', 'state_dir': ''}


def pack(kind, side='Frontend', **fields):
    return dict({'jsonClass': side + 'Message$' + kind}, **fields)


def text(message):
    return json.dumps(message, separators=(',', ':'), ensure_ascii=False)


def clean(value, limit=24):
    """A name as it may be shown, or '' if there is nothing left of it."""
    if not isinstance(value, str):
        return ''
    return ''.join(c for c in value if c.isprintable()).strip()[:limit]


def clock(seconds):
    return '%d:%05.2f' % (seconds // 60, seconds % 60) if 0 < seconds < 9999 else '--'


def number(value, low, high, other=0):
    """A number within these bounds, or the other one."""
    good = isinstance(value, (int, float)) and not isinstance(value, bool) and low <= value <= high  # false for NaN as well
    return value if good else other


def driver_name(value):
    return value if isinstance(value, str) and value in CARS else 'frantic'


def checked_words(data):
    """What a player tells the room, with only what belongs there, or None."""
    data = json.loads(data)
    kind = data.get('type')
    if kind not in range(4) or isinstance(kind, bool):
        return None
    if kind != REGULAR:
        return {'type': int(kind), 'totalTime': number(data.get('totalTime'), 0, 99999, 9999.0), 'bestTime': number(data.get('bestTime'), 0, 99999, 9999.0),
                'characterName': driver_name(data.get('characterName'))}
    track = data.get('trackName')
    out = {'type': REGULAR, 'isReady': data.get('isReady') is True, 'characterName': driver_name(data.get('characterName')),
           'playerMessage': clean(data.get('playerMessage'), 200), 'trackName': track if isinstance(track, str) and track in TRACKS else '',
           'aiCount': int(number(data.get('aiCount'), 0, 11)), 'aiStrength': int(number(data.get('aiStrength'), 0, 4)), 'lapsCount': int(number(data.get('lapsCount'), 0, 99))}
    if data.get('drives') is True:
        out['drives'] = True
    return out


def checked_race(data, names):
    """The start of a race in a player's own room."""
    data = json.loads(data)
    people = [{'name': p['name'], 'cartype': driver_name(p.get('cartype'))} for p in data['humandata'][:12] if p.get('name') in names]
    field = [{'cartype': driver_name(c.get('cartype'))} for c in data.get('aidata', [])[:max(0, 12 - len(names))]]
    host = data['hostinfo']
    return {'humandata': people, 'aidata': field, 'hostinfo': {
        'trackName': host['trackName'] if host.get('trackName') in list(TRACKS) else 'dam',
        'aiStrength': int(number(host.get('aiStrength'), 0, 4)), 'lapsCount': int(number(host.get('lapsCount'), 1, 99, 3))}}


PLACE = dict({k: 1e5 for k in 'x y z velx vely velz lappos'.split()}, velangx=1e7, velangy=1e7, velangz=1e7, rotx=2, roty=2, rotz=2, rotw=2, steering=10)


def checked_place(car):
    """Where a car is, or None if that can't be."""
    out = {'timestamp': int(car['timestamp'])}
    if not 0 <= out['timestamp'] < 1 << 53:
        return None
    for key, most in PLACE.items():
        value = car.get(key, 1 if key == 'rotw' else 0)
        if isinstance(value, bool) or not isinstance(value, (int, float)) or not -most <= value <= most:
            return None
        out[key] = value
    out.update(lap=int(number(car.get('lap'), 0, 1000)), isAcc=car.get('isAcc') is True, isBrake=car.get('isBrake') is True)
    return out


class Purse:
    """So much at once, and so much a second after that."""

    def __init__(self, most, rate):
        self.most, self.rate, self.left, self.at = most, rate, most, time.monotonic()

    def pay(self):
        now = time.monotonic()
        self.left, self.at = min(self.most, self.left + (now - self.at) * self.rate), now
        if self.left < 1:
            return False
        self.left -= 1
        return True


class Purses:
    """One for each address, and forgotten when there are too many of them."""

    def __init__(self, most, rate):
        self.kind, self.all = (most, rate), {}

    def pay(self, address):
        if address not in self.all:
            if len(self.all) > 5000:
                self.all = {a: p for a, p in self.all.items() if time.monotonic() - p.at < p.most / p.rate}
                if len(self.all) > 5000:
                    return False
            self.all[address] = Purse(*self.kind)
        return self.all[address].pay()


class Client:
    """One connection to the lobby."""

    def __init__(self, server, reader, writer):
        self.server, self.reader, self.writer = server, reader, writer
        self.ip = writer.get_extra_info('peername')[0]
        self.name, self.room = '', None
        self.ready, self.character, self.told = False, 'frantic', ''
        self.outgoing = asyncio.Queue(200)
        self.spoke = deque(maxlen=120)

    def send(self, message, gap=GAP):
        try:
            self.outgoing.put_nowait((message if isinstance(message, str) else text(message), gap))
        except asyncio.QueueFull:
            self.writer.close()

    async def write_all(self):
        while True:
            message, gap = await self.outgoing.get()
            self.writer.write(message.encode())
            await self.writer.drain()
            await asyncio.sleep(gap)

    async def run(self):
        sender = asyncio.ensure_future(self.write_all())
        self.send(pack('Greeting', serverName='MultiSlider', verMajor=0, verMinor=8, verRevision=0), GAP_ANSWER)
        decoder, waiting, parts, letters = json.JSONDecoder(), '', 0, codecs.getincrementaldecoder('utf-8')('replace')
        try:
            while True:
                # Whoever is in a room may be silent. All others have come to go into one.
                data = await (self.reader.read(16384) if self.room else asyncio.wait_for(self.reader.read(16384), 120))
                if not data:
                    break
                if data.startswith(Original.HELLO):
                    sender.cancel()
                    await Original(self.server, self.reader, self.writer, self.ip).run(data)
                    break
                # Messages follow each other with nothing between, and one may come in parts.
                waiting += letters.decode(data)
                while waiting:
                    waiting = waiting.lstrip()
                    if not waiting:
                        break
                    if waiting[0] != '{':
                        raise ValueError('not a message')
                    try:
                        message, end = decoder.raw_decode(waiting)
                    except ValueError:
                        parts += 1
                        if len(waiting) > MAX_MESSAGE or parts > 100:
                            raise
                        break
                    waiting, parts = waiting[end:], 0
                    self.limit()
                    self.handle(message)
        except WRONG as error:
            LOG.info('%s (%s) sent something wrong: %s', self.name or 'someone', self.ip, clean(str(error), 80))
        except (ConnectionError, OSError, asyncio.TimeoutError):
            pass
        finally:
            sender.cancel()
            if self.room:
                self.room.leave(self)
            self.writer.close()

    def limit(self):
        now = time.monotonic()
        if len(self.spoke) == self.spoke.maxlen and now - self.spoke[0] < 4:
            raise ValueError('too many messages')
        self.spoke.append(now)

    def handle(self, message):
        kind = str(message.get('jsonClass', '')).rpartition('$')[2]
        if kind == 'Envelop':
            if self.room and message.get('roomName') == self.room.name:
                self.room.handle(self, json.loads(message['data']))
        elif kind == 'CreateRoom':
            self.create(message)
        elif kind == 'JoinRoom':
            room = self.server.rooms.get(message.get('roomName'))
            name = clean(message.get('playerName'))
            if self.room or not room or not name:
                self.send('SUCK')
            else:
                room.join(self, name)
        elif kind == 'CloseRoom':
            if self.room and self.room.players[0] is self and not self.room.house:
                self.room.close()
        else:
            raise ValueError('unknown message ' + kind[:40])

    def create(self, message):
        name, room = clean(message.get('playerName')), clean(message.get('roomName'), 32)
        if room in self.server.rooms:
            self.send('ROOM')
        elif self.room or not name or not room or len(self.server.rooms) >= self.server.max_rooms:
            self.send('SUCK')
        else:
            made = Room(self.server, room, clean(message.get('description'), 64), int(message['playersLimit']),
                        int(message['playersReserved']), clean(message.get('userParam'), 64))
            self.server.rooms[room] = made
            self.name, self.room = name, made
            made.players.append(self)
            LOG.info('%s opened the room "%s"', name, room)
            self.send(made.info(), GAP_ANSWER)


class Room:
    house = False

    def __init__(self, server, name, description, limit, reserved, user=''):
        self.server, self.name, self.description, self.user = server, name, description, user
        self.limit, self.reserved = max(1, min(limit, 12)), max(0, min(reserved, 11))
        self.players, self.session = [], None

    @property
    def host(self):
        return self.players[0].name if self.players else ''

    def info(self, players=True):
        info = {'name': self.name, 'host': self.host, 'description': self.description, 'playersLimit': self.limit,
                'playersReserved': self.reserved, 'playersNumber': len(self.players), 'userParam': self.user}
        if players:
            info['players'] = [p.name for p in self.players]
        return info

    def listed(self):
        """What the list of rooms shows."""
        return self.info(False)

    def tell(self, message, but=None, gap=GAP):
        for player in self.players:
            if player is not but:
                player.send(message, gap)

    def update(self, who, flags, but=None):
        self.tell(pack('Update', room=self.info(), data='', sender=who, toSelf=but is None, flags=flags), but)

    def join(self, client, name):
        if len(self.players) >= self.limit - self.reserved:
            client.send('FULL')
        elif any(p.name == name for p in self.players) or name == self.host:
            client.send('NAME')
        else:
            client.name, client.room, client.ready, client.told, client.drives = name, self, False, '', False
            self.players.append(client)
            # Everybody takes the grid in this order. The program of 1998 can only be at the back, see Guest.
            self.players.sort(key=lambda p: p.car if isinstance(p, Guest) else 0)
            LOG.info('%s joined "%s", %d there', name, self.name, len(self.players))
            client.send(self.info(), GAP_ANSWER)
            self.update(name, JOINED, client)
            # What the others said before the newcomer came: their cars, and whether they are ready.
            for player in self.players:
                if player.told and player is not client:
                    client.send(pack('Message', sender=player.name, data=player.told, toSelf=False))

    def leave(self, client):
        if client not in self.players:
            return
        led = self.players[0] is client
        self.players.remove(client)
        client.room = None
        LOG.info('%s left "%s", %d there', client.name, self.name, len(self.players))
        if self.session:
            self.session.quit(client.name)
        if self.players or self.house:
            self.update(client.name, LEFT | (NEW_HOST if led and not self.house else 0))
        else:
            self.server.rooms.pop(self.name, None)

    def words(self, words):
        """The server says something to everybody here."""
        self.tell(pack('Message', sender='SERVER', data=text({
            'type': REGULAR, 'isReady': False, 'characterName': 'frantic', 'playerMessage': words, 'trackName': '',
            'aiCount': 0, 'aiStrength': 0, 'lapsCount': 0}), toSelf=False))

    def close(self):
        for player in self.players:
            player.send(pack('Ejected', flags=EJECTED | CLOSED_BY_HOST))
            player.room = None
        self.players = []
        self.server.rooms.pop(self.name, None)

    def said(self, client, data):
        """What a player tells the others: chat, readiness, a finished race."""
        kind = data.get('type')
        if kind == REGULAR:
            client.ready = data.get('isReady') is True
            client.drives = data.get('drives') is True  # can run the computer's cars for the others
            client.character = clean(data.get('characterName')) or 'frantic'
            client.told = text(dict(data, playerMessage=''))[:1000]
        elif kind == RACE_TIME and self.session:
            self.session.finished(client.name)
            self.server.finished(self, client, float(data.get('totalTime', 0)), float(data.get('bestTime', 0)))

    def handle(self, client, message):
        kind = str(message.get('jsonClass', '')).rpartition('$')[2]
        leads = self.players[0] is client and not self.house
        if kind == 'Message':
            try:
                data = checked_words(message['data'])
            except WRONG:
                data = None
            if data:
                self.tell(pack('Message', sender=client.name, data=text(data), toSelf=bool(message.get('toSelf'))),
                          None if message.get('toSelf') else client)
                self.said(client, data)
        elif kind == 'LeaveRoom':
            self.leave(client)
        elif kind == 'StartSession' and leads:
            self.start(text(checked_race(message['data'], [p.name for p in self.players])))
        elif kind == 'EjectPlayer' and leads:
            for player in self.players[1:]:
                if player.name == message.get('playerName'):
                    player.send(pack('Ejected', flags=EJECTED))
                    self.leave(player)
                    break
        elif kind == 'Reconfigure' and leads:
            limit, reserved = max(1, min(int(message['playersLimit']), 12)), max(0, int(message['playersReserved']))
            if len(self.players) > limit - reserved:
                client.send(pack('ReconfigureSuck'))
            else:
                self.limit, self.reserved = limit, reserved
                self.tell(pack('ReconfigureSucc', room=self.info()))

    def start(self, data, driver=None):
        if self.session:
            self.session.end()
        self.session = self.server.new_session(self)
        self.session.driver = driver or self.host
        for player in self.players:
            player.ready = False
            player.told = player.told.replace('"isReady":true', '"isReady":false')
        LOG.info('race in "%s": %s', self.name, ', '.join(p.name for p in self.players))
        self.tell(pack('SessionStarted', ip=self.server.address, port=self.server.race_port, name=self.name,
                       id=self.session.number, data=data), gap=GAP_LOADING)


class HouseRoom(Room):
    """Always open. The server is its host but no player, so nobody sees a car for it."""
    house = True
    host = 'SERVER'

    def __init__(self, server, name, tracks, laps, needed, bots, level):
        self.bots, self.level = max(0, min(bots, 11)), level if level in LEVELS else 'novice'
        super().__init__(server, name, 'Always open' + (', %d computer cars' % self.bots if self.bots else ''), 12, 0)
        self.tracks, self.laps, self.needed = tracks, laps, needed
        self.at, self.starts, self.told, self.idle = 0, None, None, None
        self.key = os.urandom(16)

    def about(self):
        """For the list that the program of 1998 shows. It counts the server as a player."""
        return self.key + struct.pack('<7I', 0x44, 40, len(self.players) + 1, 0, 0, 0, 0) + self.name.encode('latin-1', 'replace')[:63].ljust(64, b'\0')

    @property
    def open(self):
        """Whoever comes in now is in the next race, and need not sit through another."""
        return not self.session and len(self.players) < self.limit

    def listed(self):
        """New versions of the game show the first word in place of the host, which is always the server here."""
        return dict(self.info(False), description='%s. %s' % ('Racing' if self.session else 'Waiting' if self.players else 'Open', self.description))

    @property
    def track(self):
        return self.tracks[self.at % len(self.tracks)]

    def next(self):
        return 'Next: %s, %d lap%s' % (TRACKS.get(self.track, self.track), self.laps, 's' if self.laps > 1 else '')

    def computers(self):
        """How many of the twelve places go to the computer's cars. They make room for players."""
        return min(self.bots, 12 - len(self.players)) if self.driver() else 0

    def driver(self):
        """The one whose machine drives them: who has been here longest and has a version that can."""
        return next((p for p in self.players if p.drives), None)

    def announce(self, words=''):
        data = text({'type': REGULAR, 'isReady': True, 'characterName': 'frantic', 'playerMessage': words, 'trackName': self.track,
                     'aiCount': self.computers(), 'aiStrength': LEVELS[self.level][0] if self.bots else 0, 'lapsCount': self.laps})
        self.tell(pack('Message', sender=self.host, data=data, toSelf=False))

    def join(self, client, name):
        super().join(client, name)
        if client.room is self:
            if self.session:
                self.announce('A race is on. You are in the next one.')
            self.announce(self.next())

    def said(self, client, data):
        super().said(client, data)
        words = str(data.get('playerMessage', '')).strip().lower()
        if words == '!skip' and not self.session:
            self.at += 1
            self.starts = None
            self.announce(self.next())

    def tick(self, now):
        """Four times a second. Everybody ready starts it in 5 seconds. Otherwise with the computer's cars it takes one, without
        them half of the players, and 20 seconds, as some may not find the button."""
        ready = sum(p.ready for p in self.players)
        enough = ready if self.computers() else len(self.players) >= self.needed and ready * 2 >= len(self.players)
        if self.session or not ready or not enough:
            if self.starts and self.players and not self.session:
                self.announce('Waiting for players to be ready')
            if ready and not enough and not self.session and self.told != 'more':
                # Only the newer versions can drive the computer's cars, so an original has to wait for company.
                self.told = 'more'
                self.announce('Waiting for another player')
            self.starts = None
            return
        wait = 5 if ready == len(self.players) else 20
        if self.starts is None or self.starts > now + wait:
            self.starts, self.told = now + wait, None
        left = int(self.starts - now + 0.99)
        if left != self.told and (left in (20, 10) or left <= 5):
            self.told = left
            if left > 0:
                self.announce('Starting in %d' % left)
        if now >= self.starts:
            self.starts = None
            driver, level, field = self.driver(), 0, []
            if self.computers():
                level, field = LEVELS[self.level]
                field = [DRIVERS[i] for i in field if DRIVERS[i] not in [p.character for p in self.players]]
                field = random.sample(field, min(len(field), self.computers()))
            race = {'humandata': [{'name': p.name, 'cartype': p.character} for p in self.players], 'aidata': [{'cartype': c} for c in field],
                    'hostinfo': {'trackName': self.track, 'aiStrength': level, 'lapsCount': self.laps}}
            if field:
                race['hostinfo']['driver'] = driver.name
            self.start(text(race), driver.name if field else None)
            self.at += 1


class Racer:
    __slots__ = ('address', 'stamp', 'data', 'heard', 'push', 'purse')

    def __init__(self, address, push):
        self.address, self.stamp, self.data, self.heard, self.push = address, 0, '', time.monotonic(), push
        self.purse = Purse(200, 100)  # they send 20 a second


class Original:
    """A player with the program of 1998 and our DINPUT.dll beside it, which hands over what the game asks of DirectPlay.
    Among themselves these games need no more than a list of rooms and somebody to pass their messages on.
    Messages: u16 size of what follows, u8 kind, then little endian fields."""
    HELLO = b'\x0a\x00\x01PSLIDE98'
    LIST, CREATE, JOIN, PLAYER, SEND, DESCRIBE, LEAVE, CAME, WENT, LOST, ROOM, PLAYERS = range(2, 14)
    ABOUT = 108  # a room: 16 bytes id, u32 flags, most, now, four of the game's own, 64 bytes name
    CLOSED = 0x21  # nobody new, nobody may join: while a race is on

    def __init__(self, server, reader, writer, ip):
        self.server, self.reader, self.writer, self.ip = server, reader, writer, ip
        self.room, self.id, self.guest, self.purse = None, 0, None, Purse(2000, 400)  # they send 60 frames a second, and answers

    async def run(self, data):
        self.writer.write(b'PSLIDE98')
        self.server.originals.add(self)
        try:
            while True:
                while len(data) >= 2 and len(data) >= 2 + int.from_bytes(data[:2], 'little'):
                    size = int.from_bytes(data[:2], 'little')
                    if size < 1:
                        raise ValueError('an empty message')
                    if not self.purse.pay():
                        raise ValueError('too many messages')
                    self.handle(data[2], data[3:2 + size])
                    data = data[2 + size:]
                more = await asyncio.wait_for(self.reader.read(16384), 300)
                if not more:
                    break
                data += more
                if self.writer.transport.get_write_buffer_size() > 1 << 20:
                    break  # does not listen any more
        except WRONG + (LookupError, StopIteration, struct.error, asyncio.TimeoutError) as error:
            LOG.info('an original at %s sent something wrong: %s', self.ip, clean(str(error), 80))
        finally:
            self.leave()
            self.server.originals.discard(self)

    def tell(self, kind, data=b''):
        if not self.writer.transport.is_closing():
            self.writer.write(struct.pack('<HB', len(data) + 1, kind) + data)

    def handle(self, kind, data):
        if self.guest and kind in (self.PLAYER, self.SEND, self.LEAVE):
            if kind == self.PLAYER and not self.id:
                self.id = Guest.ID
                self.tell(self.PLAYERS, struct.pack('<II', Guest.HOST, self.id))
                self.tell(kind, struct.pack('<I', self.id))
                self.guest.welcome()
            elif kind == self.SEND and self.id and len(data) >= 9:
                self.guest.heard(data[8:])
            elif kind == self.LEAVE:
                self.leave()
        elif kind == self.LIST:
            houses = sorted((r for r in self.server.rooms.values() if r.house), key=lambda r: (not r.open, r.name))
            self.tell(kind, b''.join(r.about() for r in (houses + list(self.server.original_rooms.values()))[:32]))
        elif kind == self.CREATE:
            good = self.server.own_rooms and len(data) == self.ABOUT and not self.room and len(self.server.original_rooms) < self.server.max_rooms
            if good:
                self.room = OriginalRoom(self.server, data)
                self.room.members.append(self)
                self.tell(self.ROOM, self.room.about())
            self.tell(kind, struct.pack('<I', good))
        elif kind == self.JOIN:
            house = next((r for r in self.server.rooms.values() if r.house and r.key == data[:16]), None)
            if house and not self.room and not self.guest:
                good = len(house.players) < min(house.limit, 11)
                if good:
                    self.guest = Guest(self, house)
                    self.tell(self.ROOM, house.about())
                self.tell(kind, struct.pack('<I', good))
                return
            room = self.server.original_rooms.get(data[:16])
            good = bool(room and not self.room and not room.flags & self.CLOSED and len(room.members) < 12)
            if good:
                self.room = room
                room.members.append(self)
                self.tell(self.ROOM, room.about())
            self.tell(kind, struct.pack('<I', good))
        elif kind == self.PLAYER and self.room and not self.id:
            self.room.count += 1
            self.id = self.room.count << 12 | 7
            others = [m for m in self.room.members if m.id and m is not self]
            self.tell(self.PLAYERS, b''.join(struct.pack('<I', m.id) for m in others + [self]))
            self.tell(kind, struct.pack('<I', self.id))
            for other in others:
                other.tell(self.CAME, struct.pack('<I', self.id))
            LOG.info('an original joined "%s", %d there', self.room.name, len(self.room.members))
        elif kind == self.SEND and self.room and self.id and len(data) >= 8:
            to = int.from_bytes(data[:4], 'little')
            for other in self.room.members:
                if other is not self and other.id and to in (0, other.id):
                    other.tell(kind, struct.pack('<II', self.id, to) + data[8:])
        elif kind == self.DESCRIBE and self.room and len(data) == self.ABOUT:
            self.room.describe(data)
            for member in self.room.members:
                member.tell(self.ROOM, self.room.about())
        elif kind == self.LEAVE:
            self.leave()

    def leave(self):
        guest, self.guest = self.guest, None
        if guest:
            guest.gone()
        room, self.room = self.room, None
        if room:
            room.members.remove(self)
            for other in room.members:
                other.tell(self.WENT, struct.pack('<I', self.id))
            LOG.info('an original left "%s", %d there', room.name, len(room.members))
            if not room.members:
                self.server.original_rooms.pop(room.key, None)
        self.id = 0


def turn(a, b):
    """The turn b followed by the turn a, both x, y, z, w."""
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz)


def turned(vector):
    """The turn around this axis, by its length."""
    size = math.sqrt(sum(v * v for v in vector))
    part = math.sin(size / 2) / size if size > 1e-6 else 0.5
    return vector[0] * part, vector[1] * part, vector[2] * part, math.cos(size / 2)


def between(old, new):
    """What turns old into new, as an axis with the angle for its length."""
    x, y, z, w = turn(new, (-old[0], -old[1], -old[2], old[3]))
    if w < 0:
        x, y, z, w = -x, -y, -z, -w
    size = math.sqrt(x * x + y * y + z * z)
    part = 2 * math.atan2(size, w) / size if size > 1e-6 else 2
    return x * part, y * part, z * part


class Track:
    """Where a car is at any moment. News of it comes a few times a second and not evenly. The original works out the speed of a
    car from the last two places it was told, so between the news it has to be told a smooth way. This goes on from the last
    news by speed and turn, and lets what was wrong before fade away."""
    # The other versions tell their speed as an impulse: mass 45, 60 steps a second. For turns it is measured, z the other way.
    SPEED, TURN = 0.75, 0.016
    AHEAD, FADE = 0.6, 9.0

    def __init__(self):
        self.stamp, self.offset, self.data = None, 0, {}
        self.place, self.speed, self.around, self.spin = (0, 0, 0), (0, 0, 0), (0, 0, 0, 1), (0, 0, 0)
        self.news, self.since = 0, 0
        self.off, self.drift, self.askew, self.swing = ((0, 0, 0),) * 4

    def heard(self, data, now):
        stamp = float(data['timestamp']) / 1000
        if self.stamp is not None and stamp <= self.stamp:
            return
        place, speed, spin = ([float(data[k + a]) for a in 'xyz'] for k in ('', 'vel', 'velang'))
        around = [float(data['rot' + a]) for a in 'xyzw']
        size = math.sqrt(sum(v * v for v in around))
        if not size > 0.01 or not all(-1e5 < v < 1e5 for v in place + speed + spin):
            return
        # The sender's clock, by the news that came quickest.
        offset = now - stamp
        fresh = self.stamp is None or abs(offset - self.offset) > 1
        shown = None if fresh else self.moment(now)
        self.offset = offset if fresh or offset < self.offset else self.offset + (offset - self.offset) * 0.02
        self.stamp, self.news, self.data = stamp, stamp + self.offset, data
        self.place, self.around = place, [v / size for v in around]
        self.speed = [v / self.SPEED for v in speed[:2]] + [-speed[2] / self.SPEED]
        self.spin = [v * self.TURN for v in spin[:2]] + [-spin[2] * self.TURN]
        self.off = self.drift = self.askew = self.swing = (0, 0, 0)
        if shown:
            here = self.moment(now)
            off = [a - b for a, b in zip(shown[0], here[0])]
            if sum(v * v for v in off) < 3600:
                self.since, self.off, self.askew = now, off, between(here[1], shown[1])
                self.drift, self.swing = ([a - b for a, b in zip(shown[i], here[i])] for i in (2, 3))

    def moment(self, now):
        """Its place, turn, speed and spin."""
        ahead = max(-0.1, min(self.AHEAD, now - self.news))
        rest = max(0, now - self.since)
        fade = math.exp(-self.FADE * rest)
        # Without a jerk: it starts with the speed that was shown last.
        push = [d + self.FADE * o for o, d in zip(self.off, self.drift)]
        twist = [d + self.FADE * o for o, d in zip(self.askew, self.swing)]
        off = [(o + p * rest) * fade for o, p in zip(self.off, push)]
        askew = [(o + p * rest) * fade for o, p in zip(self.askew, twist)]
        still = ahead == self.AHEAD
        speed = [(0 if still else v) + p * fade - self.FADE * o for v, p, o in zip(self.speed, push, off)]
        spin = [(0 if still else v) + p * fade - self.FADE * o for v, p, o in zip(self.spin, twist, askew)]
        around = turn(turned(askew), turn(turned([v * ahead for v in self.spin]), self.around))
        return [p + v * ahead + o for p, v, o in zip(self.place, self.speed, off)], around, speed, spin


class Guest:
    """An original in a house room, among the other versions. To the lobby and the race this is a client like any other. To the
    game of 1998 it is the host: that game has a table of names and values which the host keeps for everybody, a few signals to
    start and end a race, and many times a second a frame with the places of the cars. Every guest has the server for itself, so
    the numbers of the cars are nobody else's business."""
    HOST, ID = 0x1007, 0x2007
    WHO_IS_MASTER, ASSOCIATE, DISASSOCIATE, STORE, BUNDLE, SPOINT, LOCK, LOAD = 0x0e, 0x0f, 0x10, 0x12, 0x13, 0x14, 0x15, 0x17
    PLAY, END_PREP, END, DONE, FRAME, CHAT = 0x19, 0x1a, 0x1b, 0x1d, 0x20, 0x21
    INT, FLOAT, STRING, BYTES, LIST = 0, 1, 2, 3, 6
    PATIENCE = 10  # seconds that the other versions let pass between the start of the session and the lights, for those who load slowly
    CAR_TYPES = ('feral max', 'mustang', 'pickup', 'exotic', 'orc', 'skeeto', 'supercar')
    drives = False

    def __init__(self, line, house):
        self.server, self.line, self.house, self.ip = line.server, line, house, line.ip
        self.server.guest_numbers += 1
        self.number = -self.server.guest_numbers
        self.server.guests[self.number] = self
        self.name, self.room, self.ready, self.character, self.told = '', None, False, 'frantic', ''
        self.born = time.monotonic()
        self.sent, self.expected, self.early = 0, 0, {}
        self.table = {}  # what the game knows
        taken = [p.car for p in house.players if isinstance(p, Guest)] + [g.car for g in self.server.guests.values() if g is not self and g.house is house]
        # Its own number, from the last down, and in the lobby whose number is which. The number is its place on the grid.
        self.car, self.slots = next(n for n in range(11, 0, -1) if n not in taken), {}
        self.stage, self.waits, self.phase = 0, None, 'lobby'
        self.race, self.cars, self.count, self.start, self.finish = None, {}, 0, 0, None
        self.last, self.extra, self.stamp, self.lap = None, {}, 0, (0, 0.0)
        self.missing, self.places, self.shown, self.typed, self.late = [], {}, -1, '', None
        self.times, self.known = {}, {}  # who has finished the race, and what the others were last seen doing

    def clock(self):
        return time.monotonic() - self.born

    # ---- what goes to the game

    def write(self, data):
        self.line.tell(Original.SEND, struct.pack('<II', self.HOST, Guest.ID) + data)

    def say(self, kind, data=b''):
        """Something that must arrive, and in order. The game does this by numbers and answers."""
        body = bytes((kind,)) + data
        self.write(struct.pack('<BII', 1, len(body) + 8, self.sent) + body)
        self.sent += 1

    def store(self, section, key, kind, data):
        if isinstance(data, str):
            data = data.encode('latin-1', 'replace') + b'\0'
        elif not isinstance(data, bytes):
            data = struct.pack('<f' if kind == self.FLOAT else '<i', data)
        if self.table.get((section, key)) != data:
            self.table[section, key] = data
            self.say(self.STORE, b'\0\0' + section.encode() + b'\0' + key.encode() + b'\0' + struct.pack('<BI', kind, len(data)) + data)

    def welcome(self):
        self.say(1, b'\4\2')
        self.say(self.WHO_IS_MASTER, struct.pack('<I', self.HOST))
        self.store('car %d info' % self.car, 'state', self.INT, 1)
        self.store('car connections', 'car %d' % self.car, self.BYTES, struct.pack('<I', self.ID))
        number = lambda n: (self.INT, struct.pack('<i', n))
        tracks, cars = (b'\0'.join(x.encode() for x in names) + b'\0' for names in (TRACKS, self.CAR_TYPES))
        table = {'options': {'speedup': number(0)},
                 'availability': {'tracks': (self.LIST, tracks), 'car types': (self.LIST, cars), 'car 0 tracks': (self.LIST, tracks), 'car 0 car types': (self.LIST, cars)},
                 'track info': {'track': (self.STRING, self.house.track.encode() + b'\0'), 'laps': number(self.house.laps)}}
        table['options'].update({'game structure': number(1), 'game difficulty': number(0), 'cheats': number(0), 'noof foxes': number(1),
                                 'foxhounds time': (self.FLOAT, struct.pack('<f', 240)), 'simulated latency': (self.FLOAT, struct.pack('<f', 0))})
        data = b''
        for section, values in table.items():
            data += section.encode() + b'\0'
            for key, (kind, value) in values.items():
                data += key.encode() + b'\0' + struct.pack('<BI', kind, len(value)) + value
                self.table[section, key] = value
            data += b'\0'
        self.say(self.BUNDLE, struct.pack('<I', len(data) + 1) + data + b'\0')
        self.row(0, self.house.name, 'frantic', 1, self.HOST)
        self.say(self.ASSOCIATE, struct.pack('<BIB', self.car, self.ID, 0))

    def row(self, car, name, character, state, connection):
        """One car: a line in the lobby, a car in the race."""
        info = 'car %d info' % car
        self.store('car connections', 'car %d' % car, self.BYTES, struct.pack('<I', connection))
        self.store(info, 'name', self.STRING, name)
        self.store(info, 'character key', self.STRING, character if character in CARS else 'frantic')
        self.store(info, 'car type', self.STRING, CARS.get(character, CARS['frantic']))
        self.store(info, 'has CD', self.INT, 1)
        self.store(info, 'state', self.INT, state)

    def clear(self, car):
        if self.table.get(('car connections', 'car %d' % car), b'\xff' * 4) != b'\xff' * 4:
            self.store('car connections', 'car %d' % car, self.BYTES, b'\xff' * 4)
            self.store('car %d info' % car, 'name', self.STRING, '')
            self.store('car %d info' % car, 'state', self.INT, 0)

    def sync(self):
        """The room as it is now, into the table. Only what is new goes out."""
        self.store('track info', 'track', self.STRING, self.house.track)
        self.store('track info', 'laps', self.INT, self.house.laps)
        self.row(0, self.house.name, 'frantic', 1, self.HOST)
        others = [p for p in self.house.players if p is not self]
        for player in [p for p in self.slots if p not in others]:
            self.clear(self.slots.pop(player))
        for player in others:
            if player not in self.slots:
                free = [n for n in range(1, 12) if n != self.car and n not in self.slots.values()]
                if not free:
                    continue
                self.slots[player] = free[0]
            self.row(self.slots[player], player.name, player.character, 2 if player.ready else 1, 0x10007 + (self.slots[player] << 12))

    def chat(self, car, words):
        self.say(self.CHAT, struct.pack('<BB', car, 1) + words.encode('latin-1', 'replace')[:60] + b'\0')

    # ---- what the game says

    def heard(self, data):
        if len(data) > 4096:
            raise ValueError('too long a message')
        kind = data[0]
        if kind == 1 and len(data) >= 10:
            size, number = struct.unpack('<II', data[1:9])
            self.write(struct.pack('<BI', 3, number))
            if self.expected <= number < self.expected + 256:
                self.early[number] = data[9:]
            while self.expected in self.early:
                body = self.early.pop(self.expected)
                self.expected += 1
                self.signal(body[0], body[1:])
        elif kind == 0 and len(data) >= 2:
            if data[1] == 0x0b and len(data) >= 6:
                self.write(b'\0\x0c' + data[2:6] + struct.pack('<f', self.clock()))
            elif data[1] == self.FRAME:
                self.frame(data[2:])

    def signal(self, kind, data):
        if kind == self.STORE and len(data) > 8:
            section, key = data[2:].split(b'\0')[:2]
            at = 2 + len(section) + 1 + len(key) + 1
            what, size = struct.unpack('<BI', data[at:at + 5])
            self.stored(section.decode('latin-1'), key.decode('latin-1'), what, data[at + 5:at + 5 + size])
        elif kind == self.SPOINT and len(data) >= 9:
            _, stage, phase = struct.unpack('<IIB', data[:9])
            if stage == self.stage and phase == 2 and self.waits:
                waits, self.waits = self.waits, None
                waits()
        elif kind == self.DONE and self.phase == 'racing' and self.finish is None:
            self.finish = time.monotonic()
        elif kind == self.DISASSOCIATE and data[:1] == bytes((self.car,)) and self.phase in ('loading', 'waiting', 'starting', 'racing'):
            # Escape. It goes back to the lobby without being told to.
            self.phase, self.over, self.waits, self.ready = 'podium', time.monotonic() - 7, None, False
            if self.room and self.room.session:
                self.room.session.quit(self.name)
        elif kind == self.CHAT and len(data) > 2:
            # It sends the line anew with every letter, and an empty one after Return.
            words = clean(data[2:].split(b'\0')[0].decode('latin-1'), 60)
            if not words and len(self.typed) > 1 and self.room:
                self.speak(self.typed)
            self.typed = words

    def stored(self, section, key, kind, data):
        """The game changes its own line only, and holds for true what the host makes of it."""
        mine = section == 'car %d info' % self.car
        words = data.split(b'\0')[0].decode('latin-1')
        if mine and key in ('finish time', 'best lap', 'race position') and len(data) == 4:
            self.table[section, key] = data
            return
        if not (mine and key in ('name', 'character key', 'car type', 'state', 'has CD')) and not section == 'availability':
            return
        self.table.pop((section, key), None)
        if section == 'availability':
            if key in ('car %d tracks' % self.car, 'car %d car types' % self.car) and len(data) < 900:
                self.store(section, key, kind, data)
        elif key == 'name':
            wanted = clean(words, 20) or 'Player'
            if not self.room:
                taken = [p.name for p in self.house.players] + [self.house.host]
                self.name = next(n for n in [wanted] + ['%s %d' % (wanted, i) for i in range(2, 20)] if n not in taken)
            self.store(section, key, kind, self.name)
        elif key == 'state':
            state = struct.unpack('<i', data[:4])[0]
            self.ready = state == 2
            self.store(section, key, kind, 2 if self.ready else 1)
        else:
            if key == 'character key':
                self.character = words if words in CARS else 'frantic'
            self.store(section, key, kind, data)
        if not self.room and self.name and (section, 'character key') in self.table and self.phase == 'lobby':
            self.house.join(self, self.name)
        if self.room and mine and key in ('state', 'character key'):
            self.speak()

    def speak(self, words=''):
        """To the others in the room."""
        data = text({'type': REGULAR, 'isReady': self.ready, 'characterName': self.character, 'playerMessage': words, 'trackName': '',
                     'aiCount': 0, 'aiStrength': 0, 'lapsCount': 0})
        self.room.handle(self, pack('Message', data=data, toSelf=False))

    # ---- what the lobby says

    def send(self, message, gap=GAP):
        """Where other clients are written to."""
        if not isinstance(message, dict):
            if message in ('FULL', 'NAME', 'SUCK'):
                self.line.writer.close()
            return
        kind = str(message.get('jsonClass', '')).rpartition('$')[2]
        if kind == 'SessionStarted':
            if self.phase == 'lobby' and self.table.get(('car %d info' % self.car, 'state')) == b'\2\0\0\0':
                self.load(json.loads(message['data']))
            else:
                # It may be looking at the last race's podium, and would not hear of it.
                asyncio.get_event_loop().call_soon(self.room.session.quit, self.name)
        elif kind == 'Message':
            data = json.loads(message['data'])
            words = data.get('playerMessage')
            if data.get('type') in (RACE_TIME, RACE_TIME_AI):
                who = message['sender'] if data['type'] == RACE_TIME else str(data.get('characterName'))
                self.times[who] = float(data.get('totalTime', 0)), float(data.get('bestTime', 0))
                return
            if words:
                who = next((p for p in self.slots if p.name == message['sender']), None)
                if self.phase == 'lobby':
                    self.chat(self.slots[who] if who else 0, words)
                elif not who:
                    self.late = words
        elif kind == 'Ejected':
            self.line.tell(Original.LOST)

    # ---- the race

    def load(self, race):
        self.race, self.phase = race, 'loading'
        field = [('', c['cartype']) for c in race.get('aidata', [])] + [(p['name'], p['cartype']) for p in race['humandata']]
        place = next(i for i, (name, _) in enumerate(field) if name == self.name)
        # The game puts the cars on the grid by their numbers. Those behind this one get higher numbers.
        behind = len(field) - 1 - place
        numbers = list(range(place)) + [self.car] + list(range(self.car + 1, self.car + 1 + behind))
        self.cars, self.slots, self.times, self.known, self.missing = {}, {}, {}, {}, []
        for spot, number in enumerate(numbers):
            name, character = field[spot]
            if number != self.car:
                title = name or character.title()
                self.row(number, title, character, 2, self.HOST)
                self.cars[name or spot] = number
                self.known[name or spot] = name or character, number, 0
        for number in range(12):
            if number not in numbers:
                self.clear(number)
            self.store('car %d info' % number, 'must have CD', self.INT, 1 if number in numbers else 0)
        self.store('track info', 'track', self.STRING, race['hostinfo']['trackName'])
        self.store('track info', 'laps', self.INT, race['hostinfo']['lapsCount'])
        self.count, self.finish, self.last, self.extra, self.stamp, self.lap, self.places, self.shown = 0, None, None, {}, 0, (0, 0.0), {}, -1
        self.say(self.LOCK)
        self.meet(1, self.go_load)

    def meet(self, stage, then):
        """The game waits at such a point until the host has heard from everybody."""
        self.stage, self.waits = self.stage + 1, then
        self.say(self.SPOINT, struct.pack('<IIB', self.HOST, self.stage, 0))

    def go_load(self):
        self.say(self.LOAD)
        self.meet(2, self.loaded)

    def loaded(self):
        self.phase = 'waiting'
        if self.room and self.room.session:
            self.room.session.handle(pack('Ready', playerName=self.name, push=True), (self.ip, self.number))
        else:
            self.end()

    def raced(self, message):
        """From the race: the others."""
        kind = str(message.get('jsonClass', '')).rpartition('$')[2]
        if kind == 'Start' and self.phase == 'waiting':
            self.phase, self.start = 'starting', self.clock() + self.PATIENCE
        elif kind == 'Car':
            self.placed(message['name'], json.loads(message['data']))
        elif kind == 'SessionState' and message.get('sharedData'):
            for place, car in enumerate(json.loads(message['sharedData'])):
                if car:
                    self.placed(place, car)
        elif kind == 'Quit':
            if message.get('playerName') == self.name:
                self.end()
            elif message.get('playerName') in self.cars:
                number = self.cars.pop(message['playerName'])
                self.places.pop(message['playerName'], None)
                if self.phase == 'racing':
                    self.say(self.DISASSOCIATE, struct.pack('<B', number))
                else:
                    self.missing.append(number)  # it listens to that only in the race

    def placed(self, who, data):
        if who in self.cars and 'x' in data:
            try:
                self.places.setdefault(who, Track()).heard(data, time.monotonic())
            except (KeyError, TypeError, ValueError):
                return
            self.known[who] = self.known[who][:2] + (float(data.get('lap', 0)) + float(data.get('lappos', 0)),)

    def frame(self, data):
        """Our player's car. Frames count from the start, 60 to the second."""
        if self.phase != 'racing' or len(data) < 12:
            return
        body = data[5:]
        frame, count = int.from_bytes(body[:3], 'little'), body[3] & 15
        at = 7
        for _ in range(count):
            flags = body[at]
            at += 1
            place = steer = None
            if flags & 0x80:
                if flags & 0x20:
                    place = [unpacked(body[at + i:at + i + 3]) for i in (0, 3, 6)] + [struct.unpack('b', body[at + i:at + i + 1])[0] / 127 for i in (9, 10, 11, 12)]
                    at += 13
                else:
                    place = list(struct.unpack('<7f', body[at:at + 28]))
                    at += 28
            if flags & 0x40:
                steer = struct.unpack('b', body[at:at + 1])[0] / 127 * 0.95, body[at + 1] / 255
                at += 2
            extra = None
            if flags & 0x10:
                extra = struct.unpack('<ifi', body[at:at + 12])
                at += 12
            if flags & 15 == self.car:
                self.moved(frame, place, steer, extra)

    def moved(self, frame, place, steer, extra):
        if steer:
            self.steer = steer
        if extra:
            self.lap = max(0, extra[0] + 1), extra[1]
        if not place or not all(-1e5 < v < 1e5 for v in place):
            return
        before, now = self.last, time.monotonic()
        # Sixty a second come, every third is passed on. By their numbers, as they may come in bunches.
        if before and frame < before[0] + 3:
            return
        speed, spin = [0, 0, 0], [0, 0, 0]
        if before and frame < before[0] + 60:
            steps = 60 / (frame - before[0])
            speed = [(a - b) * steps * Track.SPEED for a, b in zip(place[:3], before[1][:3])]
            old, new = ((p[4], p[5], -p[6], -p[3]) for p in (before[1], place))
            spin = [v * steps / Track.TURN for v in between(old, new)]
        self.last = frame, place, now
        self.stamp += 1
        steering, throttle = getattr(self, 'steer', (0, 0))
        # Its z points the other way, and w comes first in its rotations.
        x, y, z, w, i, j, k = (round(v, 4) for v in place)
        data = dict(x=x, y=y, z=-z, rotx=i, roty=j, rotz=-k, rotw=-w, timestamp=int(frame * 1000 / 60),
                    velx=round(speed[0], 3), vely=round(speed[1], 3), velz=round(speed[2], 3), velangx=round(spin[0], 2), velangy=round(spin[1], 2), velangz=round(-spin[2], 2),
                    isAcc=throttle > 0.1, isBrake=False, steering=round(steering, 3), lap=self.lap[0], lappos=round(self.lap[1], 4))
        if self.room and self.room.session:
            self.room.session.handle(pack('Update', playerName=self.name, timestamp=self.stamp, data=text(data)), (self.ip, self.number))

    def show(self):
        """The other cars, as one frame."""
        frame = int((self.clock() - self.start) * 60)
        if frame < 0 or frame <= self.shown or not self.places or self.line.writer.transport.get_write_buffer_size() > 32768:
            return
        self.shown = frame
        body, number, now, moment = b'', 0, time.monotonic(), self.born + self.start + frame / 60
        for who, way in self.places.items():
            data = way.data
            if not data:
                continue
            car, flags = self.cars[who], 0xC0
            (x, y, z), (i, j, k, w), _, _ = way.moment(moment)
            place = struct.pack('<7f', x, y, -z, -w, i, j, -k)
            place += struct.pack('bB', max(-127, min(127, int(float(data.get('steering', 0)) * 1.0526 * 127))), 255 if data.get('isAcc') else 0)
            if now - self.extra.get(who, 0) > 1:
                self.extra[who] = now
                flags |= 0x10
                place += struct.pack('<ifi', int(data.get('lap', 0)) - 1, float(data.get('lappos', 0)), 0)
            body += bytes((flags | car,)) + place
            number += 1
        self.count = self.count + 1 & 255
        self.write(b'\0\x20' + struct.pack('<BI', number, frame) + frame.to_bytes(3, 'little') + bytes((number, self.count, 0, 0x10)) + body)

    def end(self):
        """Back to the lobby with it."""
        if self.phase in ('racing', 'starting', 'waiting', 'loading'):
            self.phase, self.waits = 'ending', None
            self.say(self.END_PREP)
            self.meet(3, self.ended)

    def ended(self):
        info = 'car %d info' % self.car
        total, best = (struct.unpack('<f', self.table.pop((info, k), b'\0\0\x80\xbf'))[0] for k in ('finish time', 'best lap'))
        if self.finish is not None and self.room:
            self.room.handle(self, pack('Message', toSelf=False, data=text({
                'type': RACE_TIME, 'totalTime': round(total, 3), 'bestTime': round(best, 3), 'characterName': self.character})))
        # The podium: by time, then those still under way by how far they are.
        field = [(self.times.get(name, (0, 0)), number, way) for name, number, way in self.known.values()]
        field.append(((total, best) if self.finish is not None and total > 0 else (0, 0), self.car, self.lap[0] + self.lap[1]))
        field.sort(key=lambda c: (not c[0][0] > 0, c[0][0], -c[2]))
        for place, ((time_, lap), number, _) in enumerate(field):
            for key, kind, value in (('finish time', self.FLOAT, time_ or -1), ('best lap', self.FLOAT, lap or -1), ('placing', self.INT, place), ('points', self.INT, 0)):
                self.table.pop(('race results', 'car %d %s' % (number, key)), None)
                self.store('race results', 'car %d %s' % (number, key), kind, value)
        self.say(self.END)
        self.phase, self.over = 'podium', time.monotonic()
        self.ready = False
        self.store(info, 'state', self.INT, 1)
        if self.room and self.room.session:
            self.room.session.quit(self.name)

    def tick(self):
        now = time.monotonic()
        if self.phase == 'podium' and now - self.over > 8:
            # Till then it needs the names of the last race.
            for number in range(12):
                if number != self.car:
                    self.clear(number)
            self.phase, self.slots = 'lobby', {}
            if self.late:
                self.chat(0, self.late)
                self.late = None
        if self.phase == 'lobby':
            if self.line.id:
                self.sync()
        elif self.phase == 'starting':
            if not self.room or not self.room.session:
                self.end()
            elif self.start - self.clock() < 0.5:
                self.phase = 'racing'
                self.say(self.PLAY, struct.pack('<f', self.start))
                for number in self.missing:
                    self.say(self.DISASSOCIATE, struct.pack('<B', number))
        elif self.phase == 'racing':
            if not self.room or not self.room.session:
                self.end()
            elif self.finish and now - self.finish > 5:
                self.end()
            else:
                self.show()

    def gone(self):
        self.server.guests.pop(self.number, None)
        if self.room:
            self.room.leave(self)


def unpacked(data):
    """The game's own number of three bytes: a sign, 6 bits of exponent, 17 of fraction."""
    bits = int.from_bytes(data, 'little')
    if not bits:
        return 0.0
    return struct.unpack('<f', struct.pack('<I', (((bits & 0xff800000) << 2 | bits & 0x1ffff) << 6 | ((bits & 0x7e0000) + 0xc00000) << 6) & 0xffffffff))[0]


class OriginalRoom:
    def __init__(self, server, data):
        self.key, self.members, self.count = os.urandom(16), [], 0
        self.describe(data)
        server.original_rooms[self.key] = self

    def describe(self, data):
        self.flags, self.most, _, *self.own = struct.unpack('<7I', data[16:44])
        self.label = data[44:107].split(b'\0')[0]
        self.name = self.label.decode('latin-1')

    def about(self):
        return self.key + struct.pack('<7I', self.flags, self.most, len(self.members), *self.own) + self.label.ljust(64, b'\0')


class Session:
    """A race. Every player sends where their car is and gets back where all are."""

    def __init__(self, server, room, number):
        self.server, self.room, self.number = server, room, number
        self.racers = {p.name: None for p in room.players}
        self.ips = {p.name: p.ip for p in room.players}
        self.gone = set()
        self.shared, self.shared_stamp = '', 0
        self.driver, self.cars = room.host, []  # who sends the computer's cars, and the last word on each of them
        self.running, self.made, self.beat = False, time.monotonic(), 0
        self.over = False
        self.done, self.first = set(), None  # who has finished, and when the first of them did

    def send(self, racer, message):
        if racer and racer.address[1] < 0:
            guest = self.server.guests.get(racer.address[1])
            if guest:
                guest.raced(message if isinstance(message, dict) else json.loads(message) if message[0] == '{' else {})
        elif racer:
            self.server.races.sendto((message if isinstance(message, str) else text(message)).encode(), racer.address)

    def tell(self, message, but=None):
        for racer in self.racers.values():
            if racer is not but:
                self.send(racer, message)

    def go(self):
        self.running = True
        self.tell(pack('Start', 'Backend'))

    def state(self):
        now = time.monotonic()
        players = [{'name': n, 'data': r.data, 'timestamp': r.stamp, 'weak': now - r.heard > 5, 'alive': True} if r else
                   {'name': n, 'data': '', 'timestamp': 0, 'weak': False, 'alive': False} for n, r in self.racers.items()]
        return pack('SessionState', 'Backend', data=text(players), sharedData=self.shared, sharedTimestamp=self.shared_stamp)

    def merged(self, cars):
        """They come a few at a time, the others empty. Those who ask seldom get all of them."""
        if len(cars) != len(self.cars):
            self.cars = [{}] * len(cars)
        self.cars = [new or old for new, old in zip(cars, self.cars)]
        return text(self.cars)

    def handle(self, message, address):
        kind = str(message.get('jsonClass', '')).rpartition('$')[2]
        if kind == 'ClockSync':
            racer = self.known(address)
            if racer and racer.purse.pay():
                answer = text(pack('ClockSync', 'Backend', id=int(message['id']), requestTime=int(message['requestTime']),
                                   responseTime=int(time.time() * 1000))).encode()
                # The PC client stops with an error if this takes less than a millisecond.
                asyncio.get_event_loop().call_later(0.003, self.server.races.sendto, answer, address)
            return
        name = message.get('sender' if kind == 'Message' else 'playerName')
        if name not in self.racers or name in self.gone or address[0] != self.ips[name]:
            return
        racer = self.racers[name]
        if kind == 'Ready':
            if racer is None:
                racer = self.racers[name] = Racer(address, message.get('push') is True)
            racer.address, racer.heard = address, time.monotonic()
            if self.running:
                self.send(racer, pack('Start', 'Backend'))
            elif all(r or n in self.gone for n, r in self.racers.items()):
                self.go()
            else:
                self.send(racer, 'SUCC')
            return
        if racer is None or racer.address != address or not racer.purse.pay():
            return
        racer.heard = time.monotonic()
        if not self.running:
            return
        if kind == 'Update':
            stamp = int(message['timestamp'])
            if stamp <= racer.stamp:
                return
            if not 0 < stamp < 1 << 53:
                return
            car, cars = checked_place(json.loads(message['data'])) if message.get('data') else {}, None
            if car is None:
                return
            # The computer's cars. Only the one who drives them may speak for them.
            if name == self.driver and message.get('sharedData'):
                cars = [checked_place(c) if c else {} for c in json.loads(message['sharedData'])[:12]]
                if None in cars:
                    cars = None
            racer.stamp, racer.data = stamp, text(car) if car else ''
            shared = text(cars) if cars else ''
            if shared:
                self.shared, self.shared_stamp = self.merged(cars), stamp
            # Consoles ask to be sent each car as it moves, in a small packet. The PC client gets everything as an answer.
            car = None
            for other in self.racers.values():
                if other and other.push and other is not racer:
                    car = car or text(pack('Car', 'Backend', name=name, timestamp=stamp, data=racer.data))
                    self.send(other, car)
                    if shared:
                        self.send(other, pack('SessionState', 'Backend', data='[]', sharedData=shared, sharedTimestamp=stamp))
            if not racer.push:
                self.send(racer, self.state())
        elif kind == 'Quit':
            self.quit(name)

    def known(self, address):
        return next((r for r in self.racers.values() if r and r.address == address), None)

    def quit(self, name):
        if name not in self.racers or name in self.gone:
            return
        self.gone.add(name)
        self.racers[name] = None
        self.tell(pack('Quit', 'Backend', playerName=name))
        if name == self.driver and self.shared and name not in self.done and len(self.gone) < len(self.racers) and not self.over:
            # The computer's cars have gone with it, that is no race any more.
            self.over = True
            self.call_off()
            asyncio.get_event_loop().call_later(1.5, self.room.words, 'The host has left the session')
            return
        if len(self.gone) == len(self.racers):
            self.end()
        elif not self.running and all(r or n in self.gone for n, r in self.racers.items()):
            self.go()

    def finished(self, name):
        self.done.add(name)
        self.first = self.first or time.monotonic()

    def out_of_time(self):
        """In the house room nobody can hold up the next race: the server is its host, and calls it a day."""
        self.call_off()

    def call_off(self):
        LOG.info('race in "%s" called off for %s', self.room.name, ', '.join(n for n in self.racers if n not in self.gone))
        slow = [(n, r) for n, r in self.racers.items() if r]
        for name, racer in slow:
            self.quit(name)
            self.send(racer, pack('Quit', 'Backend', playerName=name))
            # A console goes back to the room by itself. The PC version would drive on, and be in the way of the next race.
            for player in self.room.players[:]:
                if player.name == name and not racer.push and name not in self.done:
                    player.send(pack('Ejected', flags=EJECTED))
                    self.room.leave(player)

    def tick(self, now):
        if self.first and self.room.house and now - self.first > self.server.finish_within:
            self.out_of_time()
            return
        if not self.running:
            if now - self.made > 20:
                for name in [n for n, r in self.racers.items() if r is None and n not in self.gone]:
                    LOG.info('%s was never ready for the race', name)
                    self.quit(name)
            return
        for name in [n for n, r in self.racers.items() if r and now - r.heard > 60]:
            LOG.info('nothing from %s for a minute', name)
            self.quit(name)
        if now - self.beat >= 2:
            self.beat = now
            self.tell(pack('KeepAlive', 'Backend', playerName='', timestamp=int(time.time() * 1000)))

    def end(self):
        self.server.sessions.pop(self.number, None)
        if self.room.session is self:
            self.room.session = None
            LOG.info('race in "%s" is over', self.room.name)
            if self.room.house and self.room.players:
                self.room.announce(self.room.next())


class LobbyDatagrams(asyncio.DatagramProtocol):
    """Asks for the list of rooms, also from a 360 looking for a server on its own network."""

    def __init__(self, server):
        self.server = server
        # The answer is far longer than the question, and the sender's address can be a lie. Nobody gets much of it unasked.
        self.purses, self.all = Purses(6, 2), Purse(200, 100)

    def connection_made(self, transport):
        self.transport = transport

    def datagram_received(self, data, address):
        if len(data) < 256 and b'GetRooms' in data and address[1] > 1023 and not self.server.shut_out(address[0]) and self.purses.pay(address[0]) and self.all.pay():
            rooms = sorted(self.server.rooms.values(), key=lambda r: (not r.house, r.house and not r.open, r.name))
            # Kept small: the PC client reads one datagram.
            self.transport.sendto(text([r.listed() for r in rooms[:32]]).encode(), address)


class RaceDatagrams(asyncio.DatagramProtocol):
    def __init__(self, server):
        self.server = server

    def datagram_received(self, data, address):
        if len(data) > MAX_MESSAGE:
            return
        try:
            outer = json.loads(data)
            session = self.server.sessions.get(int(outer['sessionId']))
            if session:
                session.handle(json.loads(outer['data']), address)
        except WRONG:
            pass


class Server:
    def __init__(self, settings):
        s = settings
        self.name, self.address = s['name'], s['address']
        self.lobby_port, self.race_port, self.page_port = (int(s[k]) for k in ('lobby_port', 'race_port', 'page_port'))
        self.max_players, self.max_rooms = int(s['max_players']), int(s['max_rooms'])
        self.finish_within = max(20, int(s['finish_within']))
        self.rooms, self.sessions, self.clients = {}, {}, set()
        self.originals, self.original_rooms, self.guests, self.guest_numbers = set(), {}, {}, 0
        self.since = time.time()
        self.newcomers, self.pages = Purses(20, 0.5), 0
        self.results = deque(maxlen=20)
        self.own_rooms = s['original_rooms'].lower() in ('yes', 'on', 'true', '1')
        self.state_dir = s['state_dir'] or os.environ.get('STATE_DIRECTORY', '.')
        self.best, self.blocked, self.away = self.kept('best_laps.json'), self.kept('blocked.json'), {}
        if s['house_room'].lower() in ('yes', 'on', 'true', '1'):
            tracks = [t.strip() for t in s['tracks'].split(',') if t.strip()]
            unknown = [t for t in tracks if t not in TRACKS]
            if unknown or not tracks:
                sys.exit('server.ini: unknown track %s. The tracks are: %s' % (', '.join(unknown) or '(none)', ', '.join(TRACKS)))
            self.house_rules = (tracks, max(1, min(int(s['laps']), 10)), max(1, int(s['needed'])), int(s['bots']), s['bot_level'].strip().lower())
            self.house_limit = max(1, min(int(s['house_rooms']), 10))
            self.open_house(clean(self.name, 32))

    def kept(self, name):
        try:
            with open(os.path.join(self.state_dir, name)) as f:
                kept = json.load(f)
            return kept if isinstance(kept, dict) else {}
        except (OSError, ValueError):
            return {}

    def keep(self, name, what):
        path = os.path.join(self.state_dir, name)
        try:
            with open(path + '.new', 'w') as f:
                json.dump(what, f)
            os.replace(path + '.new', path)
            return True
        except OSError as error:
            LOG.warning('%s not saved: %s', name, error)
            return False

    # ---- what the owner may do, see tell_server

    def shut_out(self, ip):
        return ip in self.blocked or self.away.get(ip, (0,))[0] > time.monotonic()

    def people(self):
        """Everybody's name, address, connection and room."""
        guests = {g.line.writer: g for g in self.guests.values()}
        return [(getattr(c, 'name', '') or getattr(guests.get(c.writer), 'name', '') or '-', c.ip, c.writer,
                 c.room or getattr(guests.get(c.writer), 'room', None)) for c in self.clients]

    def order(self, words):
        what, who = words[0].lower() if words else 'list', ' '.join(words[1:]).strip()
        if what == 'list':
            lines = ['%-24s %-15s  %s' % (name, ip, room.name + (', racing' if room.session else '') if room else 'not in a room') for name, ip, _, room in self.people()]
            lines = lines or ['Nobody is on.']
            if self.blocked:
                lines += ['', 'Blocked:'] + ['%-24s %-15s  since %s' % (name, ip, when) for ip, (name, when) in self.blocked.items()]
            return '\n'.join(lines)
        if what not in ('kick', 'block', 'unblock') or not who:
            return ('powerslide                     who is on, and who is blocked\npowerslide kick NAME           send a player away for ten minutes\n'
                    'powerslide block NAME          keep a player out for good. An address works too\npowerslide unblock NAME        let them in again')
        if what == 'unblock':
            found = [ip for ip, (name, _) in self.blocked.items() if who.lower() in (name.lower(), ip)]
            for ip in found:
                del self.blocked[ip]
            sent = [ip for ip, (_, name) in self.away.items() if who.lower() in (name.lower(), ip)]
            for ip in found + sent:
                self.away.pop(ip, None)
            return ('%s may come in again.' % who if self.keep('blocked.json', self.blocked) else 'That could not be saved.') if found or sent else 'Nobody by that name is blocked.'
        found = {ip: name for name, ip, _, _ in self.people() if who.lower() in (name.lower(), ip)}
        if not found and what == 'block':
            try:
                found = {str(ipaddress.IPv4Address(who)): '-'}
            except ValueError:
                pass
        if not found:
            return 'Nobody by that name is on. Try:  powerslide list'
        answer = []
        for ip, name in found.items():
            if what == 'block':
                self.blocked[ip] = name, time.strftime('%d %b %Y')
                answer.append('%s (%s) is blocked.' % (name, ip))
            else:
                self.away[ip] = time.monotonic() + 600, name
                answer.append('%s (%s) is out for ten minutes.' % (name, ip))
            others = [n for n, i, _, _ in self.people() if i == ip and n != name]
            if others:
                answer.append('At the same address, and out as well: ' + ', '.join(others))
            if ipaddress.ip_address(ip).is_private:
                answer.append('That is an address in your own network. If your router gives it to visitors from outside, it stands for all of them.')
            for _, i, writer, _ in self.people():
                if i == ip:
                    writer.close()
            LOG.info('%s: %s (%s)', what, name, ip)
        if what == 'block' and not self.keep('blocked.json', self.blocked):
            answer.append('It could not be saved, and ends when the server restarts.')
        return '\n'.join(answer)

    async def orders(self, reader, writer):
        try:
            line = await asyncio.wait_for(reader.readline(), 5)
            writer.write((self.order(line.decode('utf-8', 'replace').split()) + '\n').encode())
            await writer.drain()
        except (asyncio.TimeoutError, OSError, ValueError):
            pass
        finally:
            writer.close()

    def open_house(self, name):
        room = self.rooms[name] = HouseRoom(self, name, *self.house_rules)
        return room

    def keep_house(self, now):
        """While the house rooms are all racing or full, a newcomer finds another one. It goes when it has been empty for a while."""
        rooms = [r for r in self.rooms.values() if r.house]
        if not rooms:
            return
        spare = [r for r in rooms if r.open]
        if not spare and len(rooms) < self.house_limit and len(self.rooms) < self.max_rooms:
            for number in range(2, self.house_limit + self.max_rooms + 2):
                name = '%s %d' % (clean(self.name, 29), number)
                if name not in self.rooms:
                    self.open_house(name).at = number - 1
                    LOG.info('opened "%s"', name)
                    break
        for room in reversed(rooms[1:]):
            if room.players or room.session or len(spare) < 2:
                room.idle = None
            elif room.idle is None:
                room.idle = now
            elif now - room.idle > 30:
                spare.remove(room)
                del self.rooms[room.name]
                LOG.info('closed "%s"', room.name)

    def new_session(self, room):
        # Not to be guessed, and short enough for all versions to write it out in full.
        number = next(n for n in iter(lambda: random.SystemRandom().randrange(100000, 1000000), None) if n not in self.sessions)
        self.sessions[number] = session = Session(self, room, number)
        return session

    def finished(self, room, client, total, best):
        track = room.tracks[(room.at - 1) % len(room.tracks)] if room.house else ''
        self.results.appendleft((time.time(), room.name, TRACKS.get(track, track), client.name, total, best))
        LOG.info('%s finished in %s, best lap %s', client.name, clock(total), clock(best))
        if track and 5 < best < self.best.get(track, (9999,))[0]:
            self.best[track] = (best, client.name)
            self.keep('best_laps.json', self.best)

    async def lobby(self, reader, writer):
        ip = writer.get_extra_info('peername')[0]
        if self.shut_out(ip) or not self.newcomers.pay(ip):
            writer.close()
            return
        if len(self.clients) >= self.max_players or sum(c.ip == ip for c in self.clients) >= 12:
            writer.write(b'SERVER_IS_FULL')
            writer.close()
            return
        try:
            writer.get_extra_info('socket').setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            writer.get_extra_info('socket').setsockopt(socket.SOL_SOCKET, socket.SO_KEEPALIVE, 1)
            for option, value in (('TCP_KEEPIDLE', 20), ('TCP_KEEPINTVL', 5), ('TCP_KEEPCNT', 4)):
                if hasattr(socket, option):
                    writer.get_extra_info('socket').setsockopt(socket.IPPROTO_TCP, getattr(socket, option), value)
        except OSError:
            pass
        client = Client(self, reader, writer)
        self.clients.add(client)
        try:
            await client.run()
        finally:
            self.clients.discard(client)

    def page(self):
        e = html.escape
        out = ['<!doctype html><meta charset=utf-8><meta name=viewport content="width=device-width"><meta http-equiv=refresh content=5>'
               '<title>%s</title><style>body{font:16px system-ui,sans-serif;background:#17100a;color:#f3e6d3;max-width:44rem;margin:2rem auto;'
               'padding:0 1rem}h1{color:#ff9a1e}h2{margin-top:2rem;font-size:1.1rem;color:#ffb75c}table{width:100%%;border-collapse:collapse}'
               'td,th{text-align:left;padding:.35rem .5rem;border-bottom:1px solid #3d2a18}</style><h1>%s</h1>' % (e(self.name), e(self.name))]
        out.append('<p>%d connected, up since %s</p><h2>Rooms</h2><table><tr><th>Room<th>Players<th>Now' %
                   (len(self.clients), time.strftime('%d %b %H:%M', time.localtime(self.since))))
        for room in self.rooms.values():
            now = 'racing' if room.session else 'next: ' + TRACKS.get(room.track, room.track) if room.house else 'in the lobby'
            out.append('<tr><td>%s<td>%s<td>%s' % (e(room.name), e(', '.join(p.name for p in room.players)) or '-', e(now)))
        for room in self.original_rooms.values():
            out.append('<tr><td>%s (1998 game)<td>%d<td>%s' % (e(room.name), len(room.members), 'racing' if room.flags & Original.CLOSED else 'in the lobby'))
        out.append('</table><h2>Best laps</h2><table>')
        for track, (lap, who) in sorted(self.best.items()):
            out.append('<tr><td>%s<td>%s<td>%s' % (e(TRACKS.get(track, track)), clock(lap), e(who)))
        out.append('</table><h2>Last finishes</h2><table>')
        for when, room, track, who, total, lap in self.results:
            out.append('<tr><td>%s<td>%s<td>%s<td>%s<td>best lap %s' % (time.strftime('%H:%M', time.localtime(when)), e(track or room), e(who), clock(total), clock(lap)))
        return ''.join(out) + '</table>'

    async def web(self, reader, writer):
        async def question():
            line = await reader.readline()
            while (await reader.readline()).strip():
                pass
            return line
        self.pages += 1
        try:
            if self.pages > 30:
                return
            line = await asyncio.wait_for(question(), 5)
            good = line.startswith(b'GET / ')
            body = (self.page() if good else 'Not found').encode()
            writer.write(b'HTTP/1.0 %s\r\nContent-Type: text/html; charset=utf-8\r\nContent-Security-Policy: default-src \'none\'; style-src \'unsafe-inline\'\r\nX-Content-Type-Options: nosniff\r\nContent-Length: %d\r\n\r\n' % (b'200 OK' if good else b'404 Not Found', len(body)) + body)
            await writer.drain()
        except (asyncio.TimeoutError, ConnectionError, OSError, ValueError):
            pass
        finally:
            self.pages -= 1
            writer.close()

    async def drive_guests(self):
        due = time.monotonic()
        while True:
            due = max(due + 1 / 30, time.monotonic())
            await asyncio.sleep(due - time.monotonic())
            for guest in list(self.guests.values()):
                try:
                    guest.tick()
                except Exception:
                    LOG.exception('trouble with %s', guest.name)
                    guest.line.writer.close()

    async def run(self):
        loop = asyncio.get_event_loop()
        await asyncio.start_server(self.lobby, self.address, self.lobby_port)
        await loop.create_datagram_endpoint(lambda: LobbyDatagrams(self), local_addr=(self.address, self.lobby_port), allow_broadcast=True)
        self.races, _ = await loop.create_datagram_endpoint(lambda: RaceDatagrams(self), local_addr=(self.address, self.race_port))
        if self.page_port:
            await asyncio.start_server(self.web, self.address, self.page_port)
        place = os.environ.get('RUNTIME_DIRECTORY')
        if place:
            await asyncio.start_unix_server(self.orders, os.path.join(place, 'control'))
        LOG.info('%s, version %s: lobby on %d, races on %d, page on %d', self.name, VERSION, self.lobby_port, self.race_port, self.page_port)
        asyncio.ensure_future(self.drive_guests())
        while True:
            await asyncio.sleep(0.25)
            now = time.monotonic()
            for each in list(self.sessions.values()) + [r for r in self.rooms.values() if r.house]:
                try:
                    each.tick(now)
                except Exception:  # one race may go wrong, not all of them
                    LOG.exception('trouble in a race')
                    if isinstance(each, Session):
                        each.end()
            self.keep_house(now)


def tell_server(words):
    """sudo powerslide ...: a word to the server that runs on this machine."""
    try:
        with socket.socket(socket.AF_UNIX) as line:
            line.settimeout(10)
            line.connect('/run/powerslide/control')
            line.sendall((' '.join(words).replace('\n', ' ') + '\n').encode())
            answer = b''
            while True:
                more = line.recv(65536)
                if not more:
                    break
                answer += more
        print(answer.decode().rstrip())
    except PermissionError:
        sys.exit('Run it like this:  sudo powerslide ' + ' '.join(words))
    except OSError:
        sys.exit('The server is not running. See:  sudo journalctl -u powerslide -n 20')


def main():
    if sys.argv[1:2] == ['--tell']:
        return tell_server(sys.argv[2:])
    path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), 'server.ini')
    config = configparser.ConfigParser(interpolation=None)
    config['server'] = DEFAULTS
    config.read(path, encoding='utf-8')
    # The system's journal has the time already.
    logging.basicConfig(level=logging.INFO, format='%(message)s' if os.environ.get('JOURNAL_STREAM') else '%(asctime)s %(message)s')
    try:
        asyncio.run(Server(config['server']).run())
    except KeyboardInterrupt:
        pass
    except OSError as error:
        sys.exit('Could not start: %s. Is another copy running?' % error)


if __name__ == '__main__':
    main()

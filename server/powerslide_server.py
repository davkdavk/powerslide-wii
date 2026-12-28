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
 - Names, sizes and rates are limited, as it may face the internet.
"""
import asyncio
import configparser
import html
import json
import logging
import random
import os
import socket
import struct
import sys
import time
from collections import deque

LOG = logging.getLogger('powerslide')
VERSION = '1.4'
EJECTED, JOINED, LEFT, NEW_HOST, CLOSED_BY_HOST = 1, 2, 4, 8, 16
REGULAR, RACE_TIME, RACE_TIME_AI, CHEATS = range(4)  # MultiplayerLobbyDataType
MAX_MESSAGE = 64 * 1024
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

DEFAULTS = {
    'name': 'Powerslide Server', 'address': '0.0.0.0', 'lobby_port': '8800', 'race_port': '8700', 'page_port': '8080',
    'max_players': '64', 'max_rooms': '32',
    'finish_within': '120', 'house_room': 'yes', 'tracks': ', '.join(TRACKS), 'laps': '3', 'needed': '2', 'bots': '8', 'bot_level': 'novice', 'house_rooms': '6', 'state_dir': ''}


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
        decoder, waiting = json.JSONDecoder(), ''
        try:
            while True:
                data = await self.reader.read(16384)
                if not data:
                    break
                if data.startswith(Original.HELLO):
                    sender.cancel()
                    await Original(self.server, self.reader, self.writer, self.ip).run(data)
                    break
                # Messages follow each other with nothing between, and one may come in parts.
                waiting += data.decode('utf-8', 'replace')
                while waiting:
                    waiting = waiting.lstrip()
                    if not waiting:
                        break
                    if waiting[0] != '{':
                        raise ValueError('not a message')
                    try:
                        message, end = decoder.raw_decode(waiting)
                    except ValueError:
                        if len(waiting) > MAX_MESSAGE:
                            raise
                        break
                    waiting = waiting[end:]
                    self.limit()
                    self.handle(message)
        except (ValueError, KeyError, TypeError) as error:
            LOG.info('%s (%s) sent something wrong: %s', self.name or 'someone', self.ip, error)
        except (ConnectionError, OSError):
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
                        int(message['playersReserved']), str(message.get('userParam', ''))[:256])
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
            self.tell(pack('Message', sender=client.name, data=str(message['data']), toSelf=bool(message.get('toSelf'))),
                      None if message.get('toSelf') else client)
            try:
                self.said(client, json.loads(message['data']))
            except (ValueError, TypeError, AttributeError):
                pass  # the PC version's own business
        elif kind == 'LeaveRoom':
            self.leave(client)
        elif kind == 'Update':
            self.update(client.name, int(message.get('flags', 0)) & 0x7F, None if message.get('toSelf') else client)
        elif kind == 'StartSession' and leads:
            self.start(str(message['data']))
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
    __slots__ = ('address', 'stamp', 'data', 'heard', 'push')

    def __init__(self, address, push):
        self.address, self.stamp, self.data, self.heard, self.push = address, 0, '', time.monotonic(), push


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
        self.room, self.id = None, 0

    async def run(self, data):
        self.writer.write(b'PSLIDE98')
        self.server.originals.add(self)
        try:
            while True:
                while len(data) >= 2 and len(data) >= 2 + int.from_bytes(data[:2], 'little'):
                    size = int.from_bytes(data[:2], 'little')
                    if size < 1:
                        raise ValueError('an empty message')
                    self.handle(data[2], data[3:2 + size])
                    data = data[2 + size:]
                more = await asyncio.wait_for(self.reader.read(16384), 300)
                if not more:
                    break
                data += more
                if self.writer.transport.get_write_buffer_size() > 1 << 20:
                    break  # does not listen any more
        except (ValueError, struct.error, asyncio.TimeoutError) as error:
            LOG.info('an original at %s sent something wrong: %s', self.ip, error)
        finally:
            self.leave()
            self.server.originals.discard(self)

    def tell(self, kind, data=b''):
        self.writer.write(struct.pack('<HB', len(data) + 1, kind) + data)

    def handle(self, kind, data):
        if kind == self.LIST:
            self.tell(kind, b''.join(r.about() for r in list(self.server.original_rooms.values())[:32]))
        elif kind == self.CREATE:
            good = len(data) == self.ABOUT and not self.room and len(self.server.original_rooms) < self.server.max_rooms
            if good:
                self.room = OriginalRoom(self.server, data)
                self.room.members.append(self)
                self.tell(self.ROOM, self.room.about())
            self.tell(kind, struct.pack('<I', good))
        elif kind == self.JOIN:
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
        room, self.room = self.room, None
        if room:
            room.members.remove(self)
            for other in room.members:
                other.tell(self.WENT, struct.pack('<I', self.id))
            LOG.info('an original left "%s", %d there', room.name, len(room.members))
            if not room.members:
                self.server.original_rooms.pop(room.key, None)
        self.id = 0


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
        if racer:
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

    def merged(self, shared):
        """They come a few at a time, the others empty. Those who ask seldom get all of them."""
        try:
            cars = json.loads(shared)
            if not isinstance(cars, list) or len(cars) > 12 or all(cars):
                return shared
        except ValueError:
            return shared
        if len(cars) != len(self.cars):
            self.cars = [{}] * len(cars)
        self.cars = [new or old for new, old in zip(cars, self.cars)]
        return text(self.cars)

    def handle(self, message, address):
        kind = str(message.get('jsonClass', '')).rpartition('$')[2]
        if kind == 'ClockSync':
            if self.known(address):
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
        if racer is None or racer.address != address:
            return
        racer.heard = time.monotonic()
        if not self.running:
            return
        if kind == 'Update':
            stamp = int(message['timestamp'])
            if stamp <= racer.stamp:
                return
            racer.stamp, racer.data = stamp, str(message.get('data', ''))
            # The computer's cars. Only the one who drives them may speak for them.
            shared = str(message.get('sharedData') or '') if name == self.driver else ''
            if shared:
                self.shared, self.shared_stamp = self.merged(shared), stamp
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
            if message.get('forceBroadcast'):
                self.tell(self.state(), racer)
        elif kind == 'Message':
            self.tell(pack('Message', 'Backend', sender=name, data=str(message.get('data', ''))), racer)
        elif kind == 'RequestSync':
            number = int(message.get('seqIdx', 1025))
            if number < 1024:
                self.send(racer, pack('Ack', 'Backend', seqIdx=number))
            asyncio.get_event_loop().call_later(min(max(int(message.get('delay', 0)), 0), 60000) / 1000, self.tell,
                                                pack('Sync', 'Backend', syncId=int(message['syncId']), seqIdx=1025))
        elif kind == 'Quit':
            self.quit(name)

    def known(self, address):
        return any(r and r.address == address for r in self.racers.values())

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

    def connection_made(self, transport):
        self.transport = transport

    def datagram_received(self, data, address):
        if len(data) < 256 and b'GetRooms' in data:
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
        except (ValueError, KeyError, TypeError, AttributeError):
            pass


class Server:
    def __init__(self, settings):
        s = settings
        self.name, self.address = s['name'], s['address']
        self.lobby_port, self.race_port, self.page_port = (int(s[k]) for k in ('lobby_port', 'race_port', 'page_port'))
        self.max_players, self.max_rooms = int(s['max_players']), int(s['max_rooms'])
        self.finish_within = max(20, int(s['finish_within']))
        self.rooms, self.sessions, self.clients = {}, {}, set()
        self.originals, self.original_rooms = set(), {}
        self.numbers, self.since = 0, time.time()
        self.results = deque(maxlen=20)
        self.state_file = os.path.join(s['state_dir'] or os.environ.get('STATE_DIRECTORY', '.'), 'best_laps.json')
        try:
            with open(self.state_file) as f:
                self.best = json.load(f)
        except (OSError, ValueError):
            self.best = {}
        if s['house_room'].lower() in ('yes', 'on', 'true', '1'):
            tracks = [t.strip() for t in s['tracks'].split(',') if t.strip()]
            unknown = [t for t in tracks if t not in TRACKS]
            if unknown or not tracks:
                sys.exit('server.ini: unknown track %s. The tracks are: %s' % (', '.join(unknown) or '(none)', ', '.join(TRACKS)))
            self.house_rules = (tracks, max(1, min(int(s['laps']), 10)), max(1, int(s['needed'])), int(s['bots']), s['bot_level'].strip().lower())
            self.house_limit = max(1, min(int(s['house_rooms']), 10))
            self.open_house(clean(self.name, 32))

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
        self.numbers += 1
        self.sessions[self.numbers] = session = Session(self, room, self.numbers)
        return session

    def finished(self, room, client, total, best):
        track = room.tracks[(room.at - 1) % len(room.tracks)] if room.house else ''
        self.results.appendleft((time.time(), room.name, TRACKS.get(track, track), client.name, total, best))
        LOG.info('%s finished in %s, best lap %s', client.name, clock(total), clock(best))
        if track and 5 < best < self.best.get(track, (9999,))[0]:
            self.best[track] = (best, client.name)
            try:
                with open(self.state_file + '.new', 'w') as f:
                    json.dump(self.best, f)
                os.replace(self.state_file + '.new', self.state_file)
            except OSError as error:
                LOG.warning('best laps not saved: %s', error)

    async def lobby(self, reader, writer):
        ip = writer.get_extra_info('peername')[0]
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
        try:
            line = await asyncio.wait_for(reader.readline(), 5)
            while (await asyncio.wait_for(reader.readline(), 5)).strip():
                pass
            good = line.startswith(b'GET / ')
            body = (self.page() if good else 'Not found').encode()
            writer.write(b'HTTP/1.0 %s\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %d\r\n\r\n' % (b'200 OK' if good else b'404 Not Found', len(body)) + body)
            await writer.drain()
        except (asyncio.TimeoutError, ConnectionError, OSError, ValueError):
            pass
        finally:
            writer.close()

    async def run(self):
        loop = asyncio.get_event_loop()
        await asyncio.start_server(self.lobby, self.address, self.lobby_port)
        await loop.create_datagram_endpoint(lambda: LobbyDatagrams(self), local_addr=(self.address, self.lobby_port), allow_broadcast=True)
        self.races, _ = await loop.create_datagram_endpoint(lambda: RaceDatagrams(self), local_addr=(self.address, self.race_port))
        if self.page_port:
            await asyncio.start_server(self.web, self.address, self.page_port)
        LOG.info('%s, version %s: lobby on %d, races on %d, page on %d', self.name, VERSION, self.lobby_port, self.race_port, self.page_port)
        while True:
            await asyncio.sleep(0.25)
            now = time.monotonic()
            for session in list(self.sessions.values()):
                session.tick(now)
            for room in list(self.rooms.values()):
                if room.house:
                    room.tick(now)
            self.keep_house(now)


def main():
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

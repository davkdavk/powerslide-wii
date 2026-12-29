POWERSLIDE SERVER

For an Orange Pi or any other Linux machine that stays on. Xbox 360s, Wiis and
PCs race in the same rooms.

INSTALL

1. Copy this folder to the Orange Pi.
2. In a terminal there, inside the folder:
       sudo sh install.sh
3. It prints the server's address and a page that shows who is on.
   It now starts by itself whenever the Orange Pi does.

To update, do the same again with the new folder. Your settings stay.

PLAY FROM AN XBOX 360 OR A WII AT HOME

Pick MULTIPLAYER. It finds the server by itself.
Pick the room, then I AM READY. You race against 8 computer cars, also when
nobody else is there. The race starts 5 seconds after everybody is ready, or
20 seconds after the first one is.
Or open a room of your own to choose the track and the computer cars.

The computer cars run on the machine of the player who has been in the room
the longest. If that player leaves in the middle of a race, it is over and
everybody is back in the room. More than 4 players: the computer cars make
room, there are 12 places.

While a race is on, whoever comes next finds a second room at the top of the
list, just like the first, and so on. Spare ones go once they are empty.

PLAY FROM OUTSIDE YOUR HOME

Forward these on your router to the Orange Pi:
       TCP 8800
       UDP 8800
       UDP 8700
Your friends type your internet address in SERVER on the same screen.
On your own network, keep using the server's home address.
Leave port 8080 closed: it is only the page that shows who is on.

PLAY FROM A PC, WITH THE GOG OR STEAM GAME

Put PowerslideOnline into the folder of the game and start it. It finds the
server at home by itself. The computer cars need this version, or the
Xbox 360's of the same time: older ones join in, but can't drive them.

Powerslide Remake from ModDB works too. Its Linux version types a p in place
of a dot in the address: type the address as one number (the installer
prints it), or let linux/set-server.py put it in:
       python3 set-server.py 192.168.1.50
For its Windows version there is windows/Set Server.bat.

PLAY WITH THE ORIGINAL PROGRAM OF 1998

With the bridge (DINPUT.dll) beside powerslide.exe it finds this server under
Multi Player, TCP/IP, Join, and needs no DirectPlay. In the server's own rooms
it races the Xbox 360, the Wii, Windows and Linux. To drive the computer's
cars takes one player with a newer version; originals alone race without them.
An original can open rooms of its own only with  original_rooms = yes  in the
settings. They are for originals only, and the server can't check what the
players send each other there, so leave it off if strangers can come in.

SEND A PLAYER AWAY

       sudo powerslide                   who is on, and who is blocked
       sudo powerslide kick NAME         out for ten minutes
       sudo powerslide block NAME        out for good (an address works too)
       sudo powerslide unblock NAME      may come in again
It goes by internet address, so everybody in the same home is out as well.
Some people get a new address now and then, and could come back with it.

SETTINGS

/opt/powerslide-server/server.ini has the server's name, tracks, laps and so
on. If you update from before 1.2, add these lines there to change them:
       bots = 8
       bot_level = novice        (or advanced, expert, insane)
After a change:       sudo systemctl restart powerslide
What it is doing:     sudo journalctl -u powerslide -f
Remove it:            sudo sh install.sh remove

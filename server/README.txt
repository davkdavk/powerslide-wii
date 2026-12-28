POWERSLIDE SERVER

For an Orange Pi or any other Linux machine that stays on. Xbox 360s and
PCs race in the same rooms.

INSTALL

1. Copy this folder to the Orange Pi.
2. In a terminal there, inside the folder:
       sudo sh install.sh
3. It prints the server's address and a page that shows who is on.
   It now starts by itself whenever the Orange Pi does.

To update, do the same again with the new folder. Your settings stay.

PLAY FROM AN XBOX 360 AT HOME

Pick MULTIPLAYER. It finds the server by itself.
Pick the room, then I AM READY. The race starts when everybody is ready.
Or open a room of your own to choose the track and add computer cars.

PLAY FROM OUTSIDE YOUR HOME

Forward these on your router to the Orange Pi:
       TCP 8800
       UDP 8800
       UDP 8700
Your friends type your internet address in SERVER on the same screen.
On your own network, keep using the server's home address.
Leave port 8080 closed: it is only the page that shows who is on.

PLAY FROM A PC, ALSO WITH THE STEAM VERSION

The Steam game itself is the 1998 original and can't use this server.
Its files work with Powerslide Remake, which can:
1. Get the newest Powerslide Remake (2026-08, or 1.21) for your system:
       https://www.moddb.com/mods/powerslideremake/downloads
2. Copy data.pf, gameshell.pf and store.pf from the Steam game's folder
   into the folder with the Remake.
3. Start it, choose the multiplayer game, and type the server's address,
   your name and the room's name (Powerslide Server, unless you changed it).

SETTINGS

/opt/powerslide-server/server.ini has the server's name, tracks, laps and so
on. After a change:   sudo systemctl restart powerslide
What it is doing:     sudo journalctl -u powerslide -f
Remove it:            sudo sh install.sh remove

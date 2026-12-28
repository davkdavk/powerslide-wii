#!/usr/bin/env python3
"""Puts your server's address into Powerslide Remake for Linux, whose own box for it types a p in place of a dot.

    python3 set-server.py 192.168.1.50 [the game's folder]

Without a folder it looks in the one that it is in. It keeps a copy of the game as NAME.original, and can be run again.
"""
import ipaddress
import os
import shutil
import sys

OLD = b'78.47.85.155\0'  # the address that the game starts with


def main():
    address = sys.argv[1] if len(sys.argv) > 1 else input("Your server's address, such as 192.168.1.50: ")
    folder = sys.argv[2] if len(sys.argv) > 2 else os.path.dirname(os.path.abspath(__file__))
    try:
        address = ipaddress.IPv4Address(address.strip())
    except ValueError:
        sys.exit('That is not an address of four numbers: ' + address)
    # The same address as one number, which the game takes as well, always fits.
    new = str(address) if len(str(address)) < len(OLD) else str(int(address))
    new = new.encode().ljust(len(OLD), b'\0')

    for where, folders, files in os.walk(folder):
        for name in files:
            path = os.path.join(where, name)
            if name.endswith('.original') or os.path.islink(path) or not os.path.isfile(path):
                continue
            with open(path, 'rb') as f:
                if f.read(4) != b'\x7fELF':
                    continue
            backup = path + '.original'
            with open(backup if os.path.exists(backup) else path, 'rb') as f:
                data = f.read()
            if OLD not in data:
                continue
            if not os.path.exists(backup):
                shutil.copy2(path, backup)
            # A new file in its place, as a running program can't be written to.
            with open(path + '.new', 'wb') as f:
                f.write(data.replace(OLD, new))
            shutil.copymode(path, path + '.new')
            os.replace(path + '.new', path)
            print('Done: %s now starts with %s' % (name, new.rstrip(b'\0').decode()))
            return
    sys.exit('No Powerslide Remake found in %s. Put this file in the folder with the game, or name the folder after the address.' % folder)


if __name__ == '__main__':
    main()

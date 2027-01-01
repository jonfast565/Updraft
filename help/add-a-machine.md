# Add a machine

A machine joins with a code. It makes a key of its own and from then on proves with it who it is.

## Do it

1. In Updraft Fleet, open **Machines** and choose **Joining**.
2. Press **New code…**
3. Name the code, say for how many machines and days it is good, and press **Make code**.
4. Take the code to the machine now: it is shown only once.
5. On the machine, open Updraft, then **Settings**, press **Join a fleet…** and enter the code.

On the server's own network the code is enough. From another network, choose the root certificate there, too, compare its fingerprint, and type the server's address.

Without a window, use the command that is shown with the code, or press **Save settings file…** and put that file on the machine.

The machine is on the list after its first report. Then press **Vouch…** beside it, so that its name counts as checked.

## Questions

### The machine doesn't show up

Look at its **Settings** for a problem. Most often the server can't be reached from there, or the code was used up. To be found, the server's computer has to let UDP port 8445 in.

### It is an old computer

Tick **Old system** when you make the code. Each of those codes is for one machine.

### I set the machine up anew

Choose it under **Joining**, press **Let join again…**, and make a new code.

## See also

- [Set up a fleet](help:set-up-a-fleet)
- [Let the server approve](help:let-the-server-approve)

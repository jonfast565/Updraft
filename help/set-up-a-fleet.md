# Set up a fleet

A fleet is a server, you as its admin, and the machines that join. The console makes the server on this computer. It runs while you are logged in.

## Do it

1. Open Updraft Fleet and press **Set up a fleet…**
2. Name the fleet and yourself, and choose a password of at least 12 characters.
3. If other computers will join, tick **Other computers can join**. Give this computer's address. A certificate is needed only for computers on other networks.
4. Press **Set up**.
5. Press **Save a copy…** and put the copy of the main key on a drive that isn't always connected. This computer forgets the key after 30 days.
6. Press **Set up second factor…** The server approves things for you only with one.
7. Press **Add a machine…**

Until all is done, the **Overview** lists what is left. Choose a line to do it.

## Questions

### What is the main key for?

It decides who may approve for the fleet. Whoever has it decides everything. Without it nobody can be added or renewed.

### On Windows there is no "Set up a fleet"

The server has an installer of its own there. Once it runs, sign in to it with the console.

### Somebody else runs the server

Press **Sign in…**, then type its address, your name and your password. The list of servers shows those on this network. One that isn't proven says so: this computer can't tell yet whose it is. Under **Keys** › **Main key**, press **Choose root certificate…** and take the file you were given by whoever set the fleet up.

### The server's address has changed

On the same network machines and consoles find it again by themselves, after about ten minutes at most.

## See also

- [Set up a second factor](help:second-factor)
- [Add a machine](help:add-a-machine)
- [Let the server approve](help:let-the-server-approve)

# Old computers

Updraft has small clients for computers that newer software has left behind: Windows 3.1 to 8.1, System 6 to Mac OS 9, and early Mac OS X. One for RISC OS 5 works the same way.

## Do it

1. Copy the installer for that system to the computer, and start it. On RISC OS, drag !Updraft out of the .zip file.
2. In Updraft Fleet, open **Machines**, choose **Joining** and press **New code…**
3. Tick **Old system**, and press **Make code**.
4. Press **Save settings file…** and copy the file to the old computer.
5. Choose it there when Updraft or its installer asks to join a fleet, and compare the fingerprint.

Each of these codes is for one computer.

## Questions

### What can they do?

They install and roll back what you approve, report, and show messages. They have no terminal. Most can show their screen, but not RISC OS. What a computer can't do is switched off for it in the console.

### It says the server has no certificate

New clients join all the same: the code vouches for the server. Older ones can't. **Grant it…** leads to the server's key under **Keys**.

### How fast do they do what I send?

Within seconds, while Updraft is open there. An old Mac with a 68K processor can take up to five minutes. A computer that is off does it once Updraft is open again, if the command is still valid then.

### Do they update themselves?

Yes, once the package updraft is offered in your software, and a version of it is rolled out. Without a fleet they follow Updraft's own releases.

### It is slow

Checking an approval is a lot of arithmetic for an old processor. On the slowest it takes minutes.

### Some software isn't offered there

A package has to be made for that system. The packager says which systems a file is for.

## See also

- [Add a machine](help:add-a-machine)
- [Make a package](help:make-a-package)

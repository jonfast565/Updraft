# Join a fleet

In a fleet somebody looks after this computer from another one: they see its updates and approve what is installed.

## Do it

1. Get the file config.jsn from whoever looks after the fleet. It is made for this computer alone.
2. Copy it to this computer.
3. Open the settings and choose **Join a Fleet...**
4. Choose the file. On RISC OS, drag it to the settings window.
5. Compare the fingerprint with the one you were told, and go on only if they are the same.

## Questions

### Where does the file come from?

From Updraft Fleet on a newer computer: Machines, Joining, New code, with Old system ticked.

### The server has another address now

On the same network this computer finds it by itself, with its next check.

### The computer doesn't show up

It reports with its next check. Choose **Check Now**. The clock has to be right, too: a wrong date makes an approval too old or too new.

### Can they see my files?

No. They see the programs that Updraft looks after, and how the computer is.

## See also

- [Settings](help:settings)
- [This computer](help:this-computer)

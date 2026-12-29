# Make a package

The packager turns an installer, a disk image, an app, a script or plain files into something machines can install.

## Do it

1. In Updraft Fleet, open **Software** and press **Add…** Updraft Packager is the same page as an app of its own.
2. Drop the file, or press **Choose file…** or **Choose folder…**
3. Look over what was found out: name, ID, version and system. What is missing is said beside the button.
4. Choose where it goes. **Approved release** puts it, approved with your key, into an update folder, on GitHub or on the fleet server.
5. Press the button.

No machine installs it yet. [Offer it](help:offer-a-package), then [roll it out](help:roll-out-a-version).

## Questions

### Someone clicks through it

This installer has no silent way that the packager knows. If you know its arguments, give them and untick the box.

### What is the ID?

Machines know the product by it. Keep it the same for every version.

### Can I try it first?

Yes, without touching the system, from the command line: `updraftctl run FILE.upkg --sandbox DIR`

## See also

- [Write an installer script](help:write-an-installer)
- [Offer a package](help:offer-a-package)

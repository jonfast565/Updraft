# Make a package

The packager turns an installer, a disk image, an app, a script or plain files into something machines can install.

## Do it

1. In Updraft Fleet, open **Software** and press **Add…** Updraft Packager is the same page as an app of its own.
2. Drop the file, or press **Choose file…** or **Choose folder…**
3. Look over what was found out: name, ID, version and system. What is missing is said beside the button.
4. Choose where it goes. **Approved release** puts it, approved with your key, into an update folder, on GitHub or on the fleet server.
5. Press the button.

No machine installs it yet. [Offer it](help:offer-a-package), then [roll it out](help:roll-out-a-version).

## An installer without the agent

For computers without Updraft. No agent updates what it installs.

1. Choose the file or folder as above, and its **System**.
2. Under **Make**, choose a **Setup program (.exe)**, a **Windows Installer (.msi)**, a **Debian package (.deb)**, an **RPM package (.rpm)**, a **Mac installer (.pkg)** or a **Disk image (.dmg)**. For a Mac with System 6 to Mac OS 9 it is always a **StuffIt archive (.sit)**.
3. Fill in **Publisher** where it is asked for. For a folder, choose under **People start** which file gets a place in the menu.
4. Press **Make installer**.

It copies the files and runs nothing. Of these, agents take only an `.exe`, an `.msi`, a `.pkg`, a `.sit`, or a `.dmg` with an app on it; the others can't be an **Approved release**.

An `.exe` works on Windows 95 to 11 and can be made on every computer; `/S` installs it without questions. A Mac makes `.pkg` and `.dmg`, other computers can't. An `.msi` needs msitools: `brew install msitools` on a Mac. Its version has three numbers and nothing else. Macs have no way to remove a `.pkg`: put the app in the Trash.

## Questions

### It says that a file belongs to a system package

On Linux and Haiku, Updraft leaves the system's own files alone. Install into a folder of its own, such as `/opt/NAME`.

### Someone clicks through it

This installer has no silent way that the packager knows. If you know its arguments, give them and untick the box.

### What is the ID?

Machines know the product by it. Keep it the same for every version.

### Can I try it first?

Yes, without touching the system, from the command line: `updraftctl run FILE.upkg --sandbox DIR`

## See also

- [Write an installer script](help:write-an-installer)
- [Offer a package](help:offer-a-package)

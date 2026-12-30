# Offer a package

A package in the catalogue may be installed by the machines you choose. Offering it is the permission: without it no machine installs it.

## Do it

1. In Updraft Fleet, open **Software** and choose **Catalogue**.
2. Press **Offer…** For something machines already have, choose it under **Installed** and press **Add to catalogue…**
3. **About** is what people read: a name, one line, a picture.
4. **Who gets it** says for which groups and categories it is, and whether people see it, have to ask, and may remove it.
5. **May run** says where its releases come from and what they may do. Approve it with your key.

Nothing is installed yet. [Roll out a version](help:roll-out-a-version), [assign it](help:assign-software), or let people take it themselves.

## Questions

### Why does it need my key?

What stands under **May run** can run code on machines. The server alone may never allow that. Name, picture and who sees it need no key when the server approves.

### What is the difference between Withdraw and Remove?

**Withdraw…** keeps the entry, and nobody can install it any more. **Remove…** takes the entry away. What is installed stays in both cases.

### Does Linux update a system package past my version?

Not while the policy names a version: the machine holds it there. It then gets no security updates from the system either, until you choose a newer one.

### Why wasn't a system package removed?

Other packages need it and would have gone, too. The command's output names them. Remove those as well, or leave it.

### The page says that nowhere is set to publish to

Open **Settings** and choose **Publishing**. On a server that approves, there is nothing to choose.

## See also

- [Releases from GitHub](help:github-releases)
- [Make a package](help:make-a-package)
- [Assign software](help:assign-software)

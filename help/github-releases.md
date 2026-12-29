# Releases from GitHub

The fleet server can fetch new releases of a package from its GitHub repository. Machines still get them from the server only.

## Do it

1. In Updraft Fleet, open **Software**, choose **Catalogue** and the package, and press **Edit…**
2. Under **May run**, choose **GitHub releases** and give the repository as owner and name.
3. Approve it with your key.
4. Press **Check now** to look at once. Otherwise the server looks every 15 minutes.

Beside the button you see where the newest release stands: in the library, on its way, or why it can't be used. A release in the library isn't rolled out by itself.

## Questions

### Which releases are taken?

Only those that somebody who may release has approved with their key, for this very package. The packager makes such a release with **Release to GitHub**. Any other release on GitHub is left alone.

### The repository is private

The server needs a token that may read it. An admin gives it under **Settings**, **Server**, with **GitHub token…**

### A release I removed doesn't come back

That is meant so. Make a new version instead.

## See also

- [Offer a package](help:offer-a-package)
- [Roll out a version](help:roll-out-a-version)
- [Make a package](help:make-a-package)

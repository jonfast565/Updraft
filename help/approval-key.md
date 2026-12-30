# Your approval key

Machines do only what somebody approved with a key they know. Yours is kept on this computer and used without asking.

## Do it

For a new person:

1. They sign in to Updraft Fleet on their own computer, open **Keys** and press **New key…**
2. They choose **Me, to approve**, give their name in the fleet, and press **Make key**.
3. An admin who has the main key opens **Keys**, chooses the request under **Needs you**, and presses **Grant…**
4. The admin chooses what the person may approve, and types the fingerprint as that person reads it out, by phone for example. It is under **Your approval keys** on their computer.
5. The admin chooses the main key and confirms.

Without a window, `updraftctl cert request NAME` makes the key and the request.

For a key you have in a file, open **Keys**, choose **Your approval keys** and press **Choose key file…**

If you set up the fleet in the console, you have a key already.

## Questions

### What is the root certificate?

It says whose keys count. Its key is the main key, which is needed only to let people approve or to end that.

### Why read out the fingerprint?

The request comes through the server. Only the person who made the key can say that it is really theirs.

### My certificate ends soon

It renews with an admin's help: **Renew all (1)…** under **Keys**. Yours is prepared by itself 30 days before.

### Who else can use my key?

Whoever can use your account on this computer while you are signed in. For dangerous actions, let [two people](help:two-people) approve.

## See also

- [Keys](help:keys)
- [Two people](help:two-people)
- [A lost or stolen key](help:lost-or-stolen-key)
- [Let the server approve](help:let-the-server-approve)

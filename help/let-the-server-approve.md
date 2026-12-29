# Let the server approve

A server can approve versions, rollouts, recalls and settings that an admin asks for. You then need no key for them. Scripts, terminals and new software still need a person's key.

A fleet that the console set up can do this already. For a server that somebody started by hand, its key has to be granted once.

## Before you begin

- You are an admin with [a second factor](help:second-factor).
- You have the root key.
- You can read the server's log, or ask somebody who can. It prints the fingerprint of the server's key at each start.

## Do it

1. In Updraft Fleet, open **Accounts** and choose **Approvals**.
2. Choose the request that has the server's name, and press **Grant…**
3. For **Kind**, take Service. Tick policy, settings and software.
4. Type the fingerprint from the server's log: at least its first 8 characters.
5. Compare the rest of the fingerprint, choose the root key, and confirm.

![Granting the key of a server](pictures/grant.png)

The machines take the new list with their next check.

## Questions

### Why isn't the fingerprint shown?

The request reached you through the server. If somebody had broken into it, the key could be theirs. Only the server's own log, read on that computer, proves whose key it is.

### There is no request

The server has no key of its own yet. It gets one when its settings name an account to approve as.

### I want a person to approve everything

Under **Approvals**, choose **Everyday work**, take the one with people only, and press **Change…**

## See also

- [Set up a second factor](help:second-factor)
- [Set up a fleet](help:set-up-a-fleet)

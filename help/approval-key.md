# Your approval key

Machines do only what somebody approved with a key they know. Yours is kept on this computer and used without asking.

## Do it

For a new person:

1. On their computer, run `updraftctl cert request NAME` once. It makes the key and a request.
2. The request goes to an admin who has the root key. In Updraft Fleet they open **Accounts**, choose **Approvals** and the request, and press **Grant…**
3. They choose what the person may approve, and type the fingerprint as that person reads it out, by phone for example.
4. They choose the root key and confirm.

For a key you have in a file, open **Settings**, choose **Your approval keys** and press **Choose key file…**

If you set up the fleet in the console, you have a key already.

## Questions

### What is the root certificate?

It says whose keys count. Its own key is needed only to let people approve or to end that, so keep it on a drive in a drawer.

### Why read out the fingerprint?

The request comes through the server. Only the person who made the key can say that it is really theirs.

### My certificate ends soon

It renews with an admin's help: **Renew all…** under **Approvals**. Yours is prepared by itself 30 days before.

### Who else can use my key?

Whoever can use your account on this computer while you are signed in. For dangerous actions, let [two people](help:two-people) approve.

## See also

- [Two people](help:two-people)
- [A lost or stolen key](help:lost-or-stolen-key)
- [Let the server approve](help:let-the-server-approve)

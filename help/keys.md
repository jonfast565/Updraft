# Keys

Everything that proves who may do what is a key. **Keys** in Updraft Fleet shows all of them.

## Do it

- What needs somebody is at the top, under **Needs you**.
- For a new key, press **New key…** and say who it is for.
- To end one, choose it and press **Revoke…**
- If one is gone, press **Lost or stolen**. It shows the steps in their order.

## Questions

### Which keys are there?

- The main key: one for the fleet. It decides who may approve, and is needed for nothing else. Keep it on a drive in a drawer.
- Approval keys: one for each person, and one for the server. Machines do only what one of these approved.
- Access keys: they let programs use the server, in the name of whoever made them.
- Keys of machines: each machine makes its own when it joins, and proves with it who it is.

### Why isn't one key enough?

If a key is stolen, only what that key may do is at risk. A stolen server can't run scripts, a stolen laptop can be shut out, and the main key isn't on any of them.

### I see only a few

Whoever isn't an admin sees their own keys and the main key's certificate.

### What is "root" in updraftctl?

The main key. Its certificate is the root certificate, which every machine is set up with.

## See also

- [Your approval key](help:approval-key)
- [A lost or stolen key](help:lost-or-stolen-key)
- [Let the server approve](help:let-the-server-approve)

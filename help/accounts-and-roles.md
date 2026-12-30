# Accounts and roles

Everybody who uses the console has an account of their own on the fleet server.

- A viewer sees machines and whether they comply.
- An operator also sends what is approved, reads scripts and their output, and edits rules.
- An admin also looks after accounts and settings, and can have the server approve.

An account only lets somebody in. What they may approve is a separate matter: see [Your approval key](help:approval-key).

## Do it

1. In Updraft Fleet, open **Accounts** and press **Add…**
2. Give a user name and choose the role.
3. Copy the first password and give it to that person. It has to be changed at the first sign-in.

To change a role later, choose the account, take the new one and press **Apply…**

## Questions

### Somebody left

Choose the account, tick **Disabled** and press **Apply…** If they could approve, open **Keys**, choose them, and press **Revoke…**

### Somebody lost their phone

Choose the account and press **Reset second factor…**

### I am the only admin and can't sign in

On the computer the server runs on: `updraftfleetd user reset-password NAME --config server.json`

### Can we sign in through our company?

Yes, once the server's settings name your provider. **Signing in** has the rules for it.

## See also

- [Set up a second factor](help:second-factor)
- [Your approval key](help:approval-key)
- [A lost or stolen key](help:lost-or-stolen-key)

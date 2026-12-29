# Take a version back

When a version makes trouble, machines can go back to the one before. That always takes a person, never only the server.

## Do it

For a version that went out with a staged rollout:

1. In Updraft Fleet, open **Rollouts**, choose **Staged** and the rollout.
2. Press **Recall…**
3. Look at which version the machines go back to, and approve it with your key.

For a few machines only, choose them under **Machines**, press **Send…** and take **Roll back**.

## Questions

### Why does it need my key?

An older version may have holes that were closed since. Somebody who broke into the server could otherwise bring them back.

### A machine went back by itself

An update that fails its health check is undone at once by the machine. The rollout counts it as failed.

### The machine is up to date again after an hour

**Roll back** is for now; the approved version is still the newer one. Use **Recall…** to change it for good.

## See also

- [Roll out a version](help:roll-out-a-version)
- [Your approval key](help:approval-key)

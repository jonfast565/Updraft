# Roll out a version

A staged rollout gives a version to a few machines first, then to more. Each group is a ring, and somebody approves each one.

## Do it

1. In Updraft Fleet, open **Rollouts** and choose **Staged**.
2. Press **New…** and choose the product and the version.
3. Look at the rings. To begin with they are 5%, 25% and everyone. For each you say how long it has to stay healthy and how many failures are too many.
4. Press **Save**. Nothing has gone out yet.
5. Press **Approve ring 1…** When it has been healthy for long enough, approve the next.

![A rollout whose second ring can go out](pictures/rings.png)

## Questions

### It says Waiting

Too few machines have answered. One that is off or still busy is not counted as healthy.

### It was halted

More machines failed than you allowed. No further ring can go out, but nothing is undone. Look at the results, then press **Recall…** to [take the version back](help:take-a-version-back).

### Can I send a version without rings?

Yes: under **Machines**, choose some and press **Send…** For a lasting change use a rollout: a machine goes back to the approved version at its next check.

### Do I need my key?

Not when [the server approves](help:let-the-server-approve). It then asks for a code of your second factor instead.

## See also

- [Take a version back](help:take-a-version-back)
- [Offer a package](help:offer-a-package)
- [Two people](help:two-people)

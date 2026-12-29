# Compliance rules

A rule says how a machine should be, such as at least 10 GB free. The console shows which machines pass, and which don't.

## Do it

1. In Updraft Fleet, open **Compliance** and press **Add…**
2. Under **Fact to check**, press **Choose a fact**.
3. Choose the comparison and give the value.
4. Say for whom it is: all machines or a group.
5. Under **Fix**, you can add what repairs it.
6. Press **Save**.

Choose a rule to see the machines that fail it.

## Questions

### What does Unknown mean?

The machine hasn't reported what the rule looks at. That is never counted as a pass.

### Is the fix run by itself?

No. **Run fix…** opens it for the machines that fail, and you approve it like any script.

### One machine may fail it for a while

Tick it and press **Except 1 selected…** Give a reason and a last day.

### Can people see it on their computer?

Tick **Show on the computer** and give a line of advice, such as "Empty the bin."

### Can I be told?

Yes, by mail: see [Alerts](help:alerts).

## See also

- [Alerts](help:alerts)
- [Run a script](help:run-a-script)

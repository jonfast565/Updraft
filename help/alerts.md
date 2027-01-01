# Alerts

The fleet server can tell you by mail, or through a webhook, when something is wrong. No console has to be open for that.

## Do it

1. In Updraft Fleet, open **Settings** and choose **Alerts**. You need to be an admin.
2. Switch on what you want to hear about: machines nobody hears from, rules that fail, requests for help.
3. Switch on **Tell by mail** and fill in the mail server, or switch on **Tell a webhook**.
4. Press **Send a test mail**.
5. Press **Save**.

What is open is on the **Overview**. **Acknowledge** says that you have seen it, **Silence** keeps it quiet for a while.

## Questions

### The test mail doesn't come

The page says what the mail server answered. Most often it is the password, or the kind of encryption.

### The fleet server's certificate ends

Open **Keys** and grant the new one, which waits there. After its end the server approves nothing, and old computers stop talking to it.

### Too many mails

Make the minutes longer, or switch on **Quiet times**. What happens meanwhile comes as one message afterwards.

### I want to know when a disk fills up

Make a [compliance rule](help:compliance-rules) for it, and tick it under **Rules that fail**.

## See also

- [Compliance rules](help:compliance-rules)
- [Look after a machine](help:look-after-a-machine)

#!/bin/bash
# Runs a command in the container's desktop session, as its user.
. /tmp/session.env
exec setpriv --reuid tester --regid tester --init-groups "$@"

#!/bin/sh
# Runs at the end of the Debian installer (preseed/late_command), with the
# new system mounted at /target: puts reely's source in /opt/reely and sets up
# the one-time first-boot service that installs it.
set -e
mkdir -p /target/opt
tar -xzf /cdrom/reely/reely.tar.gz -C /target/opt
in-target cp /opt/reely/deploy/reely-firstboot.service /etc/systemd/system/
in-target systemctl enable reely-firstboot.service

# SSH key for the admin account, if one was given when building.
if [ -f /cdrom/reely/authorized_keys ]; then
    home=/target/home/@USER@
    mkdir -p "$home/.ssh"
    cp /cdrom/reely/authorized_keys "$home/.ssh/authorized_keys"
    chmod 700 "$home/.ssh"
    chmod 600 "$home/.ssh/authorized_keys"
    in-target chown -R "@USER@:@USER@" "/home/@USER@/.ssh"
fi

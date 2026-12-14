# Synchronization Server Operations

> This document concerns a separate, older CLI server. For current GUI network
> operation, select **Options → Work in network...**: the server exposes the
> currently open log and has no separate central database. Instructions:
> [network operation](./USER_GUIDE.md#network-operation--servers-and-clients).

**Network mode:** The current GUI Client/Host and
`contest_logger_server --listen` use trusted TCP. The connection is
unencrypted and does not authenticate clients; every reachable station can
register and has read/write access. Computer name, station call sign, and
operator are declared by the client, so they do not confirm its identity.
Use the server only on a trusted, closed LAN/VPN network with firewall
restrictions. Do not expose the port directly to the Internet. TLS, tokens,
and roles described in older protocol specification sections are neither
configured nor used by the current GUI/CLI.

This procedure concerns a central TCP server. The server stores data in
`central-log.sqlite` in the directory supplied with `--data-dir`; helper
files and migration backups are located alongside it in `backups/`. Do not
expose the SQLite directory through a network share. This is an operating guide
for the headless CLI server; the GUI server uses the database of the currently
open log. Do not assume that the CLI and GUI servers use the same database,
and do not run both processes in the same directory.

## Installation and First Start

1. Install the Contest Logger package for the target system according to the
   [build and packaging instructions](./BUILD_AND_RELEASE.md). The package
   does not create a service or system user.
2. Initialize the central database and verify that the server account can
   access the data directory:

   ```sh
   contest_logger_server --check --data-dir /var/lib/contest-logger
   ```

3. Start the server (default port 7443/TCP, limit 16 clients):

   ```sh
   contest_logger_server --listen \
     --data-dir /var/lib/contest-logger \
     --address 0.0.0.0 --port 7443 --max-connections 16
   ```

   For permanent operation, run this command under a system supervisor
   (for example, systemd or Windows Service Wrapper/Task Scheduler) with
   automatic restart after failure. The repository does not provide a ready
   service unit. `--check` opens/updates the database and exits; `--listen`
   keeps the server process running. The two options are mutually exclusive.
   The client limit can be set from 1–256; the default value of 16 has not
   been increased without load measurements.

## Firewall and Port

- Open only inbound TCP on the configured port (default 7443), restricted to
  trusted subnets of operator stations. Traffic is unencrypted, and the server
  does not authenticate clients. Every reachable station has read/write
  access. Never expose the service directly to the public Internet.
- On Windows, add a rule restricted to the LAN/VPN subnet (run PowerShell as
  administrator and replace the example range with your own):

  ```powershell
  New-NetFirewallRule -DisplayName "Contest Logger Server" `
    -Direction Inbound -Action Allow -Protocol TCP -LocalPort 7443 `
    -RemoteAddress "10.20.30.0/24" -Profile Domain,Private
  ```

- Set the bind address to the LAN/VPN interface if the server should not
  listen on all interfaces (`0.0.0.0`).
- Clients automatically transmit the installation UUID, computer name,
  station call sign, and operator. The UUID associates the QSO with a protocol
  session, but is not authenticated. A malicious or unwanted client on the
  available network can provide someone else's UUID or description; do not
  treat these fields as reliable confirmation of the source.
- All connected stations have read/write access. Create and import historical
  logs locally with the GUI Host; do not expose the SQLite file directly to
  other computers.

## Backup and Copy Control

The server automatically creates a backup before migrating an existing database
to a newer schema. This is not a backup schedule. Make copies regularly on
another medium; to take a simple, consistent snapshot, stop the server:

```sh
sudo systemctl stop contest-logger-server
sudo install -d -m 700 /srv/contest-logger-backups
sudo cp -a /var/lib/contest-logger/central-log.sqlite \
  "/srv/contest-logger-backups/central-log-$(date -u +%Y%m%dT%H%M%SZ).sqlite"
sudo systemctl start contest-logger-server
```

Replace the unit name and paths with values from the local installation.
Wait for the process to stop completely before copying; do not copy an active
SQLite file without its WAL/SHM. If needed, separately copy the
`/var/lib/contest-logger/backups/` directory, which contains automatic copies
from before migrations. The backup and the entire `backups/` directory contain
contest data, identifiers, and reservation history—protect them as
operational data. In a headless installation, if you use an additional
`wl_cty.dat`, protect it separately; it is not contained in the database.
Independent GUI log files contain a copy of the CTY data used. The current
trusted TCP server requires neither TLS certificates nor a credential file.

## Restoring the Central Backup

`--restore-backup` checks the integrity and structure of the copy before
installation, preserves the existing database alongside it as
`.before-restore-...sqlite`, if one exists, and then validates the open central
database. Use the same application version as the backup or a newer one:

```sh
sudo systemctl stop contest-logger-server
sudo -u contest-logger contest_logger_server \
  --restore-backup /srv/contest-logger-backups/central-log-20261020T070000Z.sqlite \
  --data-dir /var/lib/contest-logger
sudo -u contest-logger contest_logger_server \
  --check --data-dir /var/lib/contest-logger
sudo systemctl start contest-logger-server
```

If the server is not a systemd service, stop the process manually and run the
commands under the account that has write access to the data directory. After
startup, check the service logs, connect a client, and verify logs, revision,
and synchronization in **Options > Network status and
queue... > Server metrics...**. In the station table, confirm computer names,
call signs and operators, the marker identifying your station, and removal of a disconnected
station after refresh (automatically every 5 seconds or by **Refresh**). The
UUID identifies the station in the protocol, but since the network does not
require authentication, a client can impersonate another station. The name and
call sign supplied by the client are descriptive, not proof of identity. Make
a test write in an agreed-upon log and confirm receipt on the client. Do not
automatically delete the `.before-restore` file or the source backup; retain
them until restoration has been approved.

## Updates and Host Loss

Before an update, stop the server, create and verify a backup, install the new
version, and run `contest_logger_server --check --data-dir ...`. During
migration, the central database creates an additional backup before changing
the schema. Then start the server and check the logs and a test client
read/write. The protocol negotiates the version during the handshake; a client
without a common version refuses the connection. Do not update all stations
simultaneously without checking client/server compatibility.

CW coordination requires a current server and clients at all stations. An older
client can transmit without requesting approval, while a newer client will not
start new CW with an older server. At server startup or restart, the server
pauses approvals for 10 seconds. Locks are stored only in memory in the given
process: do not run independent servers for stations that need to mutually
block one another. Before switching to another host, check the actual
transmitter state; this mechanism does not control manual PTT and does not
replace a hardware interlock.

In case of host loss:

1. Block its network port/firewall and verify that backups are available.
2. On the restored host, restore `central-log.sqlite` from the latest verified
   copy and configure the listen address, port, and optional `wl_cty.dat`.
   Preserve log and server UUIDs from the backup.
3. Update the IP address/port on clients if they changed. Preserve permanent
   client outboxes; the client will retrieve changes from its cursor or perform
   a snapshot if its cursor is older than retention.
4. If no backup can be verified, do not create a new empty server under the old
   log UUID and do not allow clients to automatically rewrite the outbox.
   Isolate the clients, secure their local databases, create a new central log
   after an operator decision, and agree on manual import/reconciliation.

## Restoration Test Before Deployment

Perform the test on a copy and in a separate data directory, never on the
production database:

1. Stop the test server and copy its database into a backup.
2. Run `--restore-backup <backup> --data-dir <separate-directory>`, then
   `--check` for that directory.
3. Start the server on another port and connect a test Client. Confirm the log
   identifier, revision, QSOs, and reservations in the UI; send and receive a
   test change.
4. Record restoration time and any data loss relative to the backup time.
   Establish a backup schedule and the maximum acceptable RPO/RTO before using
   it during a contest.

The repository test automatically verifies restoration of the central revision,
QSOs and serial reservations, replay of an idempotent operation result, and
preservation of the previous database. The full-process functional test is
performed by an operator in the target environment; it is not run automatically
on production hardware.

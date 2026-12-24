# Sourced by the clients' tests: a fleet that is thrown away afterwards, and one account that publishes for it.
#
#   . tools/oldsystems/test-fleet.sh; make_fleet FOLDER
#
# Sets KEY (the account's key file) and CERT (root_certificate for the client's settings), and tells updraftctl ($CTL) whose fleet it is.
make_fleet() {
  mkdir -p "$1"
  "$CTL" cert root "Test fleet" --out "$1/root.pem" --key-out "$1/root.key" >/dev/null
  "$CTL" cert request pat --out "$1/pat.csr" --key-out "$1/pat.key" >/dev/null
  "$CTL" cert issue "$1/pat.csr" --may release,policy,software,grant --root "$1/root.pem" --root-key "$1/root.key" --trust "$1/trust.json" >/dev/null
  export UPDRAFT_ROOT="$1/root.pem" UPDRAFT_TRUST="$1/trust.json"
  KEY="$1/pat.key"; CERT=$(grep -v -- ----- "$1/root.pem" | tr -d '\r\n')
}
# allow FOLDER PRODUCT: a vendor's installer may run on the machines that get their updates from FOLDER, but not "notallowed"; with "" as third word
# it has to be an Updraft package.
allow() { [ "$2" = notallowed ] || "$CTL" catalog --folder "$1" --key "$KEY" ${3---vendor-installer} grant "$2" >/dev/null; }
# The trust file beside channels.json in FOLDER: without it a client trusts nobody.
publish_trust() { cp "$UPDRAFT_TRUST" "$UPDRAFT_TRUST.sig" "$1/"; }

# Sourced by the clients' tests: a fleet that is thrown away afterwards, and one account that publishes for it.
#
#   . tools/oldsystems/test-fleet.sh; make_fleet FOLDER
#
# Sets KEY (the account's key file) and CERT (root_certificate for the client's settings), and tells updraftctl ($CTL) whose fleet it is.
make_fleet() {
  mkdir -p "$1"
  "$CTL" cert root "Test fleet" --out "$1/root.pem" --key-out "$1/root.key" >/dev/null
  local print; print=$("$CTL" cert request pat --out "$1/pat.csr" --key-out "$1/pat.key" | grep -oE "[0-9a-f]{64}")
  "$CTL" cert issue "$1/pat.csr" --fingerprint "$print" --may release,policy,software,grant --root "$1/root.pem" --root-key "$1/root.key" --trust "$1/trust.json" >/dev/null
  export UPDRAFT_ROOT="$1/root.pem" UPDRAFT_TRUST="$1/trust.json"
  KEY="$1/pat.key"; CERT=$(grep -v -- ----- "$1/root.pem" | tr -d '\r\n')
}
# allow FOLDER PRODUCT: a vendor's installer may run on the machines that get their updates from FOLDER, but not "notallowed"; with "" as third word
# it has to be an Updraft package.
allow() { [ "$2" = notallowed ] || "$CTL" catalog --folder "$1" --key "$KEY" ${3---vendor-installer} grant "$2" >/dev/null; }
# describe FOLDER ID NAME CATEGORY PUBLISHER SUMMARY [APP-OR-PICTURE [catalog set's options]...]: what people see of a package that `allow` let in.
describe() {
  local folder=$1 id=$2 name=$3 category=$4 publisher=$5 summary=$6 picture=${7:-}; shift 6; [ $# -eq 0 ] || shift
  "$CTL" catalog --folder "$folder" --key "$KEY" --name "$name" --category "$category" --publisher "$publisher" --summary "$summary" ${picture:+--picture "$picture"} "$@" set "$id" >/dev/null
}
# stock FOLDER: names and pictures for the packages that a test published there as one, two, three... up to eight.
stock() {
  local mac=/System/Applications c
  for c in 'browsers Browsers' 'communication Communication' 'design Design & Media' 'productivity Productivity' 'security Security' 'utilities Utilities'; do
    "$CTL" catalog --folder "$1" --key "$KEY" category "${c%% *}" "${c#* }" >/dev/null
  done
  describe "$1" one Calculator utilities ACME "Adds, subtracts and more" "$mac/Calculator.app"
  describe "$1" two "Chess for Two" productivity "Knight & Sons" "A board, and somebody to play against" "$mac/Chess.app"
  describe "$1" three "Notes & Lists" productivity ACME "Write it down before it is gone" "$mac/Notes.app"
  describe "$1" four Mapmaker design "North Star" "Draws maps of places that exist" "$mac/Maps.app"
  describe "$1" five "Letter Writer Professional Edition" communication "North Star" "Letters, with stamps" "$mac/Mail.app"
  describe "$1" six "Virus Guard" security ACME "An administrator says who gets it" "" --approval on
  describe "$1" seven "Font Pack" design "" "Forty letters"
  describe "$1" eight "Web Browser" browsers "North Star" "Pages from everywhere" "$mac/Weather.app"
}
# The trust file beside channels.json in FOLDER: without it a client trusts nobody.
publish_trust() { cp "$UPDRAFT_TRUST" "$UPDRAFT_TRUST.sig" "$1/"; }

# Open Stomp firmware version: the one place it is set (docs/VERSIONING.md).
#   VERSION  MAJOR.MINOR.PATCH (semantic versioning): what users see; bump it for every release.
#   BUILD    goes up by one for every update file that is flashed or published, release or not; never reused.
VERSION = 1.0.1
BUILD = 76
#   MIN_MANAGER  the oldest Open Stomp Manager that can install this firmware; the release workflow publishes it in
#   the release's manifest (open-stomp-<VERSION>.json), and older Managers then say "update the Manager first".
MIN_MANAGER = 0.11.0

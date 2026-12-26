#!/usr/bin/env bash
# Passive Linux K12 monitor. Run in the foreground or redirect stdout to a log.
set -eu
shopt -s nullglob
inputs=(/dev/input/event-k12-*)
(( ${#inputs[@]} )) || { echo "No K12 input devices" >&2; exit 1; }
: "${OBS_KEYPAD_DEVICE:?Set the K12 vendor HID path}"
pids=()
trap 'kill "${pids[@]}" 2>/dev/null || true' EXIT
trap 'exit' INT TERM
for device in "${inputs[@]}" "$OBS_KEYPAD_DEVICE"; do
    # sysread preserves HID report boundaries and handles binary input_event records.
    perl -MTime::HiRes=time -e '
        my ($path, $hid) = @ARGV;
        open my $fh, "<", $path or die "$path: $!";
        $| = 1;
        print "Watching $path\n";
        my $size = $path eq $hid ? 64 : length(pack("l!l!SSL", (0)x5));
        while (my $n = sysread($fh, my $buf, $size)) {
            if ($path eq $hid) {
                my $kind = substr($buf,0,2) eq "\xaa\xfa" ? "light-event" : "HID";
                printf "%.6f %s %s\n", time(), $kind, unpack("H*", substr($buf,0,16));
            } else {
                my ($sec,$us,$type,$code,$value) = unpack("l!l!SSl", $buf);
                next unless $type;
                my $label = {1=>"KEY",2=>"REL",3=>"ABS",4=>"MSC",17=>"LED"}->{$type} // $type;
                printf "%d.%06d %s %s code=%d value=%d\n", $sec,$us,$path,$label,$code,$value;
            }
        }
        die "$path stopped: $!\n";
    ' "$device" "$OBS_KEYPAD_DEVICE" &
    pids+=("$!")
done
wait -n

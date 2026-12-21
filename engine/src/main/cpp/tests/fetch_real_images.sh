#!/bin/sh
# Downloads public test images for tests/real_image_check.cpp into the given directory (default ./real-images):
#   * the Kodak lossless true-colour test set (free for any use) - https://r0k.us/graphics/kodak/
#   * real camera RAW files from raw.pixls.us (CC0): a Canon EOS 5D Mark III DNG and a Panasonic DC-G9 RW2
# Then run:  lightspot_real_check <dir>
# Nothing here is part of the repository or the unit tests; the files are large and are not committed.
set -e
dir="${1:-real-images}"
mkdir -p "$dir"
for n in 01 05 08 15 19 22 23; do
  [ -f "$dir/kodim$n.png" ] || curl -fsSL -o "$dir/kodim$n.png" "https://r0k.us/graphics/kodak/kodak/kodim$n.png"
done
ua="Mozilla/5.0"
[ -f "$dir/canon5d3.dng" ] || curl -fsSL -A "$ua" -o "$dir/canon5d3.dng" "https://raw.pixls.us/data-unique/Adobe%20DNG%20Converter/Canon%20EOS%205D%20Mark%20III/5G4A9394-compressed-lossless.DNG"
[ -f "$dir/gh_g9.rw2" ] || curl -fsSL -A "$ua" -o "$dir/gh_g9.rw2" "https://raw.pixls.us/data-unique/Panasonic/DC-G9/P1000476.RW2"
echo "downloaded to $dir"

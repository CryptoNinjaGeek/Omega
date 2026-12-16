#!/bin/sh
# Copies the bought "Game Ready Space Soldiers" male soldier into
# Demo/Resources/models/soldier/ for the Rooms demo, shrinking the textures
# it needs from 4096^2 TGAs to JPEGs (macOS `sips`).
#
# The pack is licensed, so its files are not in git (see .gitignore); run
# this once on each machine that has the pack:
#
#   Demo/Rooms/prepare_soldier.sh /path/to/models/soldier
#
# Without these files the Rooms demo runs as before, just without the soldier.
set -eu

src=${1:?usage: $0 <soldier pack folder, the one holding MS_StandingPose.FBX>}
here=$(cd "$(dirname "$0")" && pwd)
out="$here/../Resources/models/soldier"
mkdir -p "$out"

cp "$src/MS_StandingPose.FBX" "$out/MS_StandingPose.FBX"
cp "$src/WalkAnimation.FBX" "$out/WalkAnimation.FBX"  # his walk cycle

# <output name> <source TGA, relative to the pack> <longest side>
convert() {
  sips -s format jpeg -s formatOptions 88 -Z "$3" "$src/$2" \
       --out "$out/$1" >/dev/null
  echo "  $1"
}

echo "Writing $out"
convert skin_diffuse.jpg         SKIN_default_Textures/MS_Skin_A_Diffuse.tga                  2048
convert skin_specular.jpg        SKIN_default_Textures/MS_Skin_A_Specular.tga                 1024
convert clothing_diffuse.jpg     OUTFIT_SpecOps_Textures/MS_Clothing_SpecOps_Diffuse.tga      2048
convert clothing_specular.jpg    OUTFIT_SpecOps_Textures/MS_Clothing_SpecOps_Specular.tga     1024
convert accessories_diffuse.jpg  OUTFIT_SpecOps_Textures/Accessories_SpecOps_Diffuse.tga      2048
convert accessories_specular.jpg OUTFIT_SpecOps_Textures/Accessories_SpecOps_Specular.tga     1024
convert scar_diffuse.jpg         FNSCAR_7-Black_Textures/FNSCAR_Black_Diffuse.tga             2048
convert scar_specular.jpg        FNSCAR_7-Black_Textures/FNSCAR_Black_Specular.tga            1024
convert px4_diffuse.jpg          Beretta_PX4_Black_Textures/PX4_Black_Diffuse.tga             1024
convert px4_specular.jpg         Beretta_PX4_Black_Textures/PX4_Black_Specular.tga            1024
echo "Done. Rebuild so resources.zip picks them up."

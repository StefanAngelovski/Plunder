RAR 4 multi-volume test fixture (random data, 300000 bytes per file).
Made with RAR 6.23 (Debian bullseye non-free; RAR 7 cannot create RAR 4):
  rar a -ma4 -m0 -v200k Game_--_fitgirl-repacks.site_--_.rar setup.exe fg-01.bin
  rar a -ma4 -m0 Changed_Setup_Files_Only.rar setup.exe   (different setup.exe)
Volumes: Game_--_fitgirl-repacks.site_--_.part1.rar .. .part3.rar

SHA-256 of originals:
b67a25744413367ebdc4a8e26ecc753ceea2c5162cc6c144223f6cac6c9f167a  setup.exe (in Game volumes)
233475251f06081f915995e6f84cb65f271d4d396d1753d4bd018f6590a86f20  fg-01.bin (in Game volumes)
9bbe89a8a9bca8b2653c1f9f8a5372c85dd2c7a253bda39e6eb438fb374bb352  setup.exe (in Changed_Setup_Files_Only.rar)

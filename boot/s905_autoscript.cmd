# Safe non-destructive chainload of NX3 EDK2 UEFI Shell from vendor U-Boot.
# Does NOT touch eMMC; remove SD/USB to boot back into Armbian.
echo "=== Chainloading Little Magic NX3 EDK2 UEFI Shell ==="
if fatload mmc 0 0x01000000 NX3_EFI.fd; then
  echo "Loaded NX3_EFI.fd from microSD, jumping to 0x01000000..."
  go 0x01000000
fi
for usbdev in 0 1 2 3; do
  if fatload usb ${usbdev} 0x01000000 NX3_EFI.fd; then
    echo "Loaded NX3_EFI.fd from USB ${usbdev}, jumping to 0x01000000..."
    go 0x01000000
  fi
done
echo "NX3_EFI.fd not found on SD or USB."

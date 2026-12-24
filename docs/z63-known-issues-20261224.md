# Known issues of this branch (2026-12-24)

Test branch, not a release. Camera: Nikon Z6III, firmware C2.01.

- Motion data: complete files are written on the camera, but the scale of the
  values depends on the frame rate and is not handled yet. Not usable for
  stabilisation.
- N-Log photos (`camera.photo.log`): failed on the camera, photos are still
  developed with the normal look.
- Photo HEIF: failed on the camera, the photos stay JPEG; cause unknown.
- Format protection is on by default, but no card has been formatted with it on
  a camera yet. Back up the card before formatting.

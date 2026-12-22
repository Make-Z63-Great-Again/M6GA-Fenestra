# Moving the Z6III C2.01 Port to another firmware

Most of a new port is the same question asked a thousand times: where is this
place in the other image? Three tools answer it. None of them changes a target,
and none of them makes a target supported.

| tool | what it does | needs |
|---|---|---|
| `fenestra.py locate-profile --partial` | finds the shared core (partitions, startup events, card files, RTOS, UI, fonts) by its structure | the new MAIN image |
| `fenestra.py locate-contacts` | carries every contact of a built Port over, and says per feature what is still open | the C2.01 image, a C2.01 `card-port` output, the new image |
| `tools/retarget_experiment.py` | writes a copy of the tree with the addresses replaced, to see how far a build gets | the same images |

Images and reports are derived from firmware. Keep them outside the repository.

```sh
python fenestra.py locate-profile --partial --firmware NEW.bin --output OUT/profile.json
python fenestra.py locate-contacts --reference C201.bin --port-build OUT/c201/port \
    --firmware NEW.bin --output OUT/contacts.json      # also writes OUT/contacts.md
```

## What counts as a contact

`host/port_contacts.py` reads them from the build, so a new hook needs no extra
list: the installed routes, the stock functions given to the linker, the windows
the Port checks before it installs anything, the Fn3 patch words, and every
address constant left in the objects. Each has a feature, taken from the symbol
or the source file.

## How a place is found

`host/firmware_match.py` cuts both images into functions and pairs them.

1. Signature: the instructions with branch targets and address immediates masked.
   Only a signature that occurs once in each image counts.
2. Call graph: callers, callees and link-order neighbours of pairs already made.
3. Another compiler version (the Zf case): registers and instruction order
   differ, so functions are compared by calls, constants, field offsets and texts.
   Pairs that contradict each other are dropped.
4. Data: the addresses that paired functions build, then equal contents, then the
   pointers inside tables and descriptors that are already paired, then the shift
   of both neighbours.

| status | meaning |
|---|---|
| found | independent evidence agrees, or a unique match by content |
| likely | one good line of evidence; read the code before using it |
| ambiguous | several candidates, or only a neighbour's shift; the address is a hint |
| missing | nothing leads to it, or the function changed at that place |

`likely` is not `found`: do not install a route on it without reading both sides.

## What an address does not tell

* **Changed constants.** `constants_changed` in the report counts immediates that
  differ in a paired function. They can be renumbered ids or moved fields.
* **Ids.** Menu rows and widgets come from one long enumeration. When a firmware
  adds an entry, all later ids move. Z6III C2.00 is two lower from 0x2988 up.
* **Structure fields** and **register use.** A route that reads `x20` is right only
  if the other compiler also keeps that value in `x20`.
* **Split addresses.** MOVZ/MOVK pairs in assembly are moved by the experiment
  tool. Pairs emitted by separate calls in C are not.
* **Repeated stock instructions.** A route handler in assembly often repeats the
  instruction it displaced. If that instruction loads half of an address, the
  handler still carries the old half. `displaced_words_changed` in `RETARGET.json`
  lists these sites.
* **Unused areas.** A free area of C2.01 that is also empty in the new image is
  reported as ambiguous on purpose. Whether it is mapped and unused must be proven.
* **Behaviour.** An address can be right and the feature still wrong.

## Order of work for a new camera

1. Run `locate-profile --partial`. A part that fails names the check that differs.
2. Run `locate-contacts`. Start with features that have no missing places, and with
   services whose model part is only an address file (`src/services/`).
3. Read every `likely` place and every changed constant in both images.
4. Write the target's own profile and address files. Do not copy the C2.01 ones and
   change the expected image: the preimage windows must be recorded again.
5. Build a Loader for that firmware. A Loader accepts only its own image, so a
   C2.01 Loader never starts a Port for another version.
6. Test in the emulator with that firmware, then on a camera, one feature at a time.

## The experiment tool

`tools/retarget_experiment.py` replaces addresses, stock words, window digests and
hook manifests in a copy of the tree. A digest or word is replaced only when the
old value is proven against the reference image. `--fix OLD=NEW` gives an answer
that was checked by hand, `--shift-ids` renumbers an id range in named files.
`RETARGET.json` in the copy lists everything that stayed unsure. The checks in the
`host/z63_*_preimages.py` files then read menus, texts and call targets in the new
image by meaning, which is a second opinion on the moved addresses.

Status: Z6III C2.00 is an experiment and not a target of this repository. Its Loader
and Port built from such a copy start in the emulator, install all routes, show the
Fenestra row in the Setup menu and give every route back at power-off. No feature
was used there. Many records are 8 bytes shorter in C2.00, and the C code still has
the C2.01 field offsets, so features that read or write such a record are wrong
until that is changed. Zf 3.01 was only searched; no Port was built for it. Nothing
here was run on a camera.

## Tests without firmware

* `tests/test_locate_contacts.py`: synthetic images for each rule above.
* `tests/test_locate_profile.py`: synthetic structures, including the Z6III card loop.
* `tests/test_smaller_targets_compile.py`: the ZR C1.10, Z9 C5.32 and Z6III C2.02
  sources still compile. It uses a filler image and says nothing about addresses.

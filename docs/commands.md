# Controls and commands

These defaults are for PSVR2 Sense controllers. "Stick click" means pressing the stick inward, not pushing it toward you.

| Control | Action |
| --- | --- |
| Left stick | Walk relative to horizontal headset facing |
| Left stick click | Jump |
| Right X | Next belt item; wraps around and includes keys and tools |
| Right Circle | Toggle crouch on/off |
| Right stick click | Open control selector; click again to activate selected action |
| Right stick left/right, selector closed | Smooth turning, if `TurnSpeed` is set |
| Right stick, selector open | Up/down browse; left/right move six entries |
| R2, selector open | Confirm selection; this press is consumed so it does not fire |
| Left Triangle | Cancel selector; otherwise Escape |
| Left Square | Inventory |
| L2 / R2 | Use/right-click / fire/left-click |
| Press either grip | Select that controller as the pointer; holding is unnecessary |
| Either Create/Options button | Recenter |
| Physical sideways lean or head tilt | Native sideways lean while the game permits it |
| Home | Recenter from keyboard |
| F2 | Goals |
| F3-F12 | Native augmentation slots 0-9 |

The last grip pressed selects the pointing controller, which stays active after release. Press the other grip to switch hands. Choose **Use mouse aiming** in the selector (or run `VRPOINTEROFF`) to leave controller pointing without snapping the view; mouse turns then move view and aim together while preserving their offset. L2 can click native menus when the left controller is the pointer; R2 can click with either pointer. The rendered weapon remains the original game model, not a fully tracked hand model.

In conversations, point at a choice and press R2, or push the right stick up or down to highlight one and confirm with R2, right stick click or the jump button. The jump button also advances the dialogue.

The control selector is a renderer panel at the same virtual distance as the HUD. It does not pause the game. Movement and weapon input are suppressed while it is open. It offers reload, put-away, scope, ammunition switching, objectives, augmentation/skills screens, augmentation slots 0-9, deactivate-all augmentations, laser, quick save, inventory and the main menu. An unavailable augmentation uses the game's normal feedback. Triangle cancels without activating an entry.

## Editing controls

For smooth turning, set `[Input] TurnSpeed` in `System/DeusExVR-controls.ini` to the right stick's top speed in degrees per second, up to 360. The default 0 turns it off.

There are three separate settings systems:

- **Physical VR buttons:** use SteamVR's controller binding editor while the mod is running. Select the running Deus Ex application and edit its gameplay actions. SteamVR stores custom bindings separately; an old custom binding can override the shipped defaults. The shipped defaults are also editable in `System/DeusExVR-bindings-psvr2.json` (PSVR2 Sense) and `System/DeusExVR-bindings-touch.json` (Quest Touch); restart the game after editing these files. The action manifest is `System/DeusExVR-actions.json`. Other controller profiles are not included in this alpha.
- **Quest Touch defaults:** see [Quest Touch controls](#quest-touch-controls).
- **Selector contents and head lean:** edit `System/DeusExVR-controls.ini` while the game is closed. The installer preserves this file on updates. `[Menu]` contains `ItemCount`, `Label0`, `Command0`, and subsequent numbered entries, up to 32. The selector is not itself a binding editor. For example, `Label0=Objectives` and `Command0=ShowGoalsWindow` replaces its first entry. `[Input] HeadLean=0` disables physical-to-native lean. Defaults are a 4 cm lateral threshold, 8 degree tilt threshold and 25 cm native lean limit. The stronger of translation and tilt determines direction; the game retains its standing, movement and collision restrictions.
- **Keyboard/mouse:** use the game's normal Controls menu; its VR profile is saved in `System/VRUser.ini`. This changes native keyboard/mouse bindings, not the SteamVR action mapping. F keys retain game functions and do not adjust VR clarity or panel distance.

SteamVR's binding system supports user customization: [Valve's SteamVR Input documentation](https://partner.steamgames.com/doc/features/steamvr/input?language=english).

`[Input] PointerPitchDegrees` in `System/DeusExVR-controls.ini` sets how far below the raw controller direction the pointer aims, from 0 to 90. The default -1 uses 39.4 degrees for Quest Touch and no change for other controllers.

## Quest Touch controls

| Control | Left | Right |
| --- | --- | --- |
| Trigger | Tap: switch the chosen augmentation. Hold and push the right stick up or down: choose one | Fire |
| Grip | Hold: inventory. Squeeze: close any other menu | Use |
| Stick | Move | Up or down: next or previous belt item |
| Stick click | Toggle crouch | Open the selector |
| Lower button | X: Escape (main menu) | A: jump |
| Upper button | Y: goals and notes | B: switch ammunition. Hold: laser sight |
| Thumb rest | Double tap: toggle walking | Double tap: toggle the scope |

- With a gun out and nothing highlighted, Use reloads. While carrying an object, one squeeze throws it and a quick double squeeze sets it down.
- In the inventory and the screens beside it, push the right stick left or right to switch tabs.
- Recenter with SteamVR's reset seated position, or Home on the keyboard.
- Aim follows the right controller as soon as a right-hand control is touched.

`[Input] QuestControls` in `System/DeusExVR-controls.ini` covers the parts that are not plain button bindings: belt items and tabs on the right stick, reloading and setting down with Use, and following SteamVR's recenter. The default -1 turns them on for Quest Touch controllers only. 0 turns them off and 1 turns them on for any controller. `BeltPushPercent` sets how far to push the stick to change belt item, from 50 to 95. The default is 85, and 0 turns it off.

## Selector command reference

| Command | Effect |
| --- | --- |
| `ReloadWeapon` | Reload held weapon |
| `PutInHand` | Put away held item |
| `ToggleScope` / `ToggleLaser` | Toggle equipped attachment. The scope is a round magnified picture of where the weapon points |
| `SwitchAmmo` | Cycle compatible ammunition |
| `NextBeltItem` / `PrevBeltItem` | Native belt cycling |
| `ShowInventoryWindow` | Inventory |
| `ShowGoalsWindow` | Objectives |
| `ShowSkillsWindow` | Skills |
| `ShowAugmentationsWindow` | Augmentation management |
| `ActivateAugmentation 0` through `ActivateAugmentation 9` | Toggle installed augmentation in the native function-key slot |
| `ActivateAllAugs` / `DeactivateAllAugs` | Enable/disable applicable installed augmentations |
| `QuickSave` | Save using the game's normal quick-save behavior |
| `ShowMainMenu` | Main menu |

## Explicit VR console commands

These are available for deliberate calibration; they have no default F-key bindings. Open the game's console using its configured console key.

| Command | Effect |
| --- | --- |
| `VRUILOWER` / `VRUIHIGHER` | Move both UI panels down/up by two degrees |
| `VRUILEVEL` | Restore original UI height |
| `VRHANDSMALLER` / `VRHANDLARGER` | Scale the first-person hand and weapon together by five percentage points |
| `VRPOINTEROFF` | Clear controller selection and return to mouse aiming |
| `VRRECENTER` | Recenter seated origin and horizontal facing |
| `VRQUALITYUP` / `VRQUALITYDOWN` | Step eye targets through 960, 1440, 1920, 2400, 2844x2900 and 3200 |
| `VRHUDLARGER` / `VRHUDSMALLER` | Change HUD angular size |
| `VRHUDDISTANCE` | Cycle HUD distance through 1.5, 2, 2.5 and 3 metres |
| `VRUIFILTER` | Toggle UI point/linear filtering |
| `VRUIBRIGHTER` / `VRUIDIM` | Change UI intensity only |
| `VRTEXTLARGER` / `VRTEXTSMALLER` | Change item-label size; inventory fonts/layout are unchanged |

These visual preferences are in `[DeusExVR]` in `System/DeusExVR.ini`. Defaults: 2400x2400 per eye, HUD 126%, 200 cm distance, point filtering, UI brightness 100%, item text 135%. Change eye resolution there if performance requires it. No OMEN, Windows GPU, power, registry or security settings are changed by this mod.

## Local comfort trial

The local comfort-test build has independent `HudDownDegrees` and `MenuDownDegrees` settings in System/DeusExVR.ini. Positive values lower the panel; zero restores original placement. The current trial is six degrees down for both, retaining the existing two-metre centre distance and text scale. Native menu pointer intersection uses the same tilted plane as rendering. World reticles and object labels retain their world alignment.

`ViewModelScalePercent=90` reduces the first-person hand/weapon model by 10% about its native model origin. It does not scale the world or change aim/collision. The hand and weapon share a mesh, so they scale together. The local selector includes Lower UI, Raise UI, Reset UI height, Smaller hand / weapon and Larger hand / weapon. No F keys are rebound. These comfort changes still need a short headset check and are not yet in the previously approved release ZIPs.

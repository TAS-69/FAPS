# Skyrim animations

*Simple at the top, every detail below.*

F.A.P.S plays Skyrim Special Edition animations straight from the packs you already have: single clips (`.hkx`) and
whole SexLab, OStim NG and SexLab P+ scenes, each actor a character and each stage looping until **Next stage**. Skyrim
itself does not have to be installed. What F.A.P.S does need is Skyrim's **skeleton file**, and that is the step most
people trip over, so this page goes through it.

## The short version

1. Get **`skeleton.hkx`** from [XP32 Maximum Skeleton Special Extended (XPMSSE)](https://www.nexusmods.com/skyrimspecialedition/mods/1988).
   It has to be the **Special Edition** one (XPMSSE), not the old Legendary Edition XP32. In the XPMSSE download it's in
   **`Skeleton Rig\HDT\meshes\actors\character\character assets\skeleton.hkx`**.
   Careful: the download has more than one folder called `character assets`. The one under `Skeleton Meshes\...` only
   holds `skeleton.nif` and `skeletonbeast.nif`, the 3D model, and that isn't what F.A.P.S needs. Take the one with
   **`skeleton.hkx`** in it.
2. Put that **`character assets`** folder (the one holding `skeleton.hkx`) in the folder where you keep your Skyrim
   packs, for example `D:\Skyrim packs\character assets\skeleton.hkx`. Every pack inside that folder finds it.
3. In game, open **Play** (numpad `*`), click **Import animation** and pick the pack's **scene file** (not its clips):

   | Pack | Pick this file |
   | --- | --- |
   | SexLab (SLAL) | `SLAnims\json\<name>.json` |
   | OStim NG | the files in `SKSE\Plugins\OStim\scenes` (hold **Ctrl** or **Shift** to pick several) |
   | SexLab P+ | `SKSE\SexLab\Registry\Source\<name>.slsb.json` |
   | A single clip | the `.hkx` itself |

If Skyrim SE is installed with XPMSSE through Vortex (or by hand), F.A.P.S usually finds the skeleton there and step 2
is not needed.

**Where are my packs?** They are the SexLab and OStim packs you already use in Skyrim. With Mod Organizer 2, each one is
in MO2's `mods` folder: right-click the mod in MO2 and choose **Open in Explorer**. With Vortex, look in Skyrim's `Data`
folder, or import straight from the downloaded archive once it is unpacked.

## What you need

- **F.A.P.S 1.0.2** or newer.
- **The animation pack**, as it came: a SexLab Animation Loader (SLAL) pack, an OStim NG pack, a SexLab P+ file together
  with the SexLab pack it patches, or single clips. Special Edition (and Anniversary Edition) files only: Legendary
  Edition files are 32-bit and are refused until they are converted for Special Edition. Many SLAL packs (Billyy's, for
  one) come in an LE and an SE download: take the **SE** one.
- **People, not creatures.** Creature packs (horses, wolves, draugr and the like) are refused: F.A.P.S plays animations
  made for people.
- **Skyrim's skeleton**: a loose `skeleton.hkx` in a folder called `character assets`, from XPMSSE.

## Why the skeleton is needed

A Skyrim clip does not name its bones. Its first track moves the skeleton's first bone, its second track the second bone,
and so on, so without the skeleton F.A.P.S cannot tell an arm from a leg. The skeleton file gives every bone its name,
its parent and its rest pose, and from there F.A.P.S fits the clip to each Crimson Desert body like any other animation.

SexLab and OStim packs are made for **XP32 Maximum Skeleton**. XP32 keeps all of Skyrim's own bones first, in Skyrim's
order, and adds its extra bones after them (weapon and shield positions, breasts, buttocks, genitals and the like).
F.A.P.S uses the body's bones and leaves the extra ones still, so a pack made for a newer XP32 than yours still plays.

Plain Skyrim does have a skeleton, but it keeps it packed inside its archives (`Skyrim - *.bsa`), and F.A.P.S does not
read those archives. So it needs the skeleton as a loose file, and XPMSSE is the usual place to get one.

## Where F.A.P.S looks for the skeleton

In this order, and the first one found is used:

1. **Beside the animation.** From the folder the clip is in, F.A.P.S goes up one folder at a time, and in each one looks
   for:
   - `character assets\skeleton.hkx`
   - `actors\character\character assets\skeleton.hkx`
   - `meshes\actors\character\character assets\skeleton.hkx`
2. **Skyrim Special Edition's own `Data` folder**, at `Data\meshes\actors\character\character assets\skeleton.hkx`. F.A.P.S
   finds Skyrim through the registry entry its installer writes, or at Steam's default folder,
   `C:\Program Files (x86)\Steam\steamapps\common\Skyrim Special Edition`.

## Step 1: put the skeleton where F.A.P.S finds it

Pick the case that matches your setup.

### Skyrim SE with XPMSSE, installed by Vortex or by hand

Vortex and manual installs put XPMSSE straight into Skyrim's `Data` folder, so there is usually nothing to do. To check,
look for this file:

`<Skyrim Special Edition>\Data\meshes\actors\character\character assets\skeleton.hkx`

If it is there and an import still says the skeleton was not found, Skyrim is probably in another Steam library or on
another drive without its registry entry: use the next case.

### Mod Organizer 2, a modpack, no Skyrim at all, or Skyrim somewhere F.A.P.S does not look

Mod Organizer 2 keeps every mod in a folder of its own and only shows them to Skyrim while Skyrim runs, so XPMSSE never
sits in `Data` where F.A.P.S could see it. Modpacks usually work the same way. Keep a copy of the skeleton with your
packs instead; it only has to be done once.

1. **Get XPMSSE.**
   - With Mod Organizer 2 you already have it: right-click **XP32 Maximum Skeleton Special Extended** in MO2's mod list
     and choose **Open in Explorer**. It is a folder such as `C:\Modding\MO2\mods\XP32 Maximum Skeleton Special Extended\`.
   - Otherwise download it from [Nexus](https://www.nexusmods.com/skyrimspecialedition/mods/1988) (a free account is
     enough; Skyrim does not need to be installed) and open the archive with 7-Zip.
2. **Find the `character assets` folder** at `meshes\actors\character\character assets`, the one with `skeleton.hkx` in
   it. XPMSSE's installer has options, so the archive may have this folder inside an option's folder; any of them with
   `skeleton.hkx` will do.
3. **Copy it next to your packs**, either way:
   - **Once for every pack (easiest):** keep your Skyrim packs together in one folder and put `character assets` in it.
     F.A.P.S walks up from each clip until it finds it:

     ```
     D:\Skyrim packs\
         character assets\
             skeleton.hkx                      <- XPMSSE's, shared by every pack below
         Some SexLab pack\
             SLAnims\json\SomePack.json        <- import this
             meshes\actors\character\animations\...
         Some OStim pack\
             SKSE\Plugins\OStim\scenes\...     <- import these
             meshes\actors\character\animations\...
     ```

   - **Per pack:** copy `character assets` into the pack's `meshes\actors\character` folder, so that it ends up at
     `<pack>\meshes\actors\character\character assets\skeleton.hkx`.

Use the Special Edition skeleton (XPMSSE). The older XP32 for Legendary Edition is a separate download, and its skeleton
is 32-bit, so it is refused like any LE file.

To check you have it right, the file must end up at one of these, counting up from the pack:

```
<your packs folder>\character assets\skeleton.hkx
<pack>\meshes\actors\character\character assets\skeleton.hkx
```

## Step 2: import

Open the Play window (numpad `*`), click **Import animation** and pick:

| What you have | What to pick | Keep |
| --- | --- | --- |
| A **SexLab** (SLAL) pack | Its scene list, `SLAnims\json\<name>.json`. Every scene in it becomes a pack | `SLAnims` and `meshes` side by side, as the pack came |
| An **OStim NG** pack | One or more scene files from `SKSE\Plugins\OStim\scenes` (pick as many as you like). Each becomes a pack | `SKSE` and `meshes` side by side |
| A **SexLab P+** file | `SKSE\SexLab\Registry\Source\<name>.slsb.json` | It holds only the scenes: import it from Skyrim's `Data` with the SexLab pack it patches installed, or put both in one folder, the patch over the pack |
| A **single clip** | The `.hkx` itself, from `meshes\actors\character\animations\...` | Nothing else needed |

The new packs appear in Play under **SexLab**, **OStim**, **SexLab P+** or **Skyrim HKX**. A scene's actors are its
characters (Female 1, Male 1...), so F.A.P.S gives a woman's part to a woman nearby. Each stage loops until you press
**Next stage** (numpad `+`), and the import's note says what was not carried over.

Once imported, a pack lives in F.A.P.S's own library (`bin64\FAPS\Packs`). It plays without the original folder and
without the skeleton from then on, so you can tidy those away.

Please don't drop whole Skyrim packs into `bin64\FAPS\Drop animations here`. That folder imports every clip on its own
(hundreds of them, for a big pack), and it cannot read SexLab or OStim scene files. Use **Import animation** for packs.

## Lots of packs

A big collection is quicker than it looks, because you import **scene files, not clips**: one SexLab pack's
`SLAnims\json` file brings in every scene it lists in one go, however many hundred clips sit under `meshes`.

1. Keep all your packs in one folder with `character assets` beside them (see [Step 1](#step-1-put-the-skeleton-where-faps-finds-it)),
   so every pack finds the skeleton without copying it about.
2. Import one pack at a time: its `SLAnims\json` file, or all of its OStim scene files at once (**Ctrl+A** in the file
   picker selects every file in the folder).
3. Read the import's note. It says how many scenes came in and what was left out, so a pack that did not come in is
   easy to spot.

Finding them again in Play:

- Imports are listed by kind: **SexLab**, **OStim**, **SexLab P+** and **Skyrim HKX**, each with its count. Click a
  list's name to fold it away.
- **Search** filters every list as you type. Scenes keep the names their animators gave them, which usually start with
  the animator's or the pack's name, so typing that finds a whole pack.
- **Remove** takes out a pack you don't want (it moves to `bin64\FAPS\Removed`, so nothing is lost).

## What is not carried over yet

- **Creatures**: clips under `meshes\actors\<creature>` are refused, because F.A.P.S plays animations made for people.
- **Props** (animated objects), **strap-ons**, the schlong's bend (**SOS**) and SexLab's **sound sets**.
- **OStim's actions** (kissing, holding hands...) and **furniture**: the import's note names them.

## When an import fails

| Message | What to do |
| --- | --- |
| "Skyrim's skeleton was not found..." | No loose `skeleton.hkx` where F.A.P.S looks: see [Step 1](#step-1-put-the-skeleton-where-faps-finds-it) |
| "This Havok file has 32-bit pointers, as Skyrim LE's do..." | A Legendary Edition file, the clip or the skeleton: use Special Edition files (XPMSSE, not the LE XP32) |
| "The animation moves bones Skyrim's skeleton here does not have..." | The clip was made for another skeleton, such as a creature's |
| "This is a creature's animation..." | Creatures are not played; pick a pack for people |
| "This is a behaviour file, not an animation." / "This is a skeleton, not an animation." | Pick the clip itself, under `animations` |
| "The SexLab scene list's clips were not found..." | Import the scene list from inside its pack, with `meshes` beside `SLAnims` |
| "The OStim scene's clips were not found..." | Import the scene from inside its pack, with `meshes` beside `SKSE` |
| "No scene could be imported... a P+ patch holds only the scenes..." | Install the SexLab pack the P+ file patches, then import the P+ file from Skyrim's `Data` (or put both in one folder, the patch over the pack) |

Still stuck? `bin64\FAPS.log` says what was found and where. Bring it to **#faps-support** on the Discord or the Posts
tab on Nexus.

## Sharing what you made

Skyrim animations belong to the people who made them. A scene exported from the Studio as a `.fapspack` plays on anyone's
game, with no Skyrim or skeleton needed on their side. But please share one only with the animator's permission, since
many SexLab and OStim authors don't allow re-uploads.

See also [Importing animations](Importing-Animations) for every other format, and [Packs and the library](Packs) for
exporting and installing packs.

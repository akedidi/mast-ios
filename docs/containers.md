<sub>[Mast](../README.md) / [Docs](../README.md#docs) / Files and settings</sub>

# Where a program's files are

**Each Windows program gets a folder of its own, its container.** It sees a normal `C:` drive there, made at its first start.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="../assets/docs/layers-dark.svg">
  <img src="../assets/docs/layers-light.svg" width="100%" alt="C: is made of two layers. The container has the program's installs, settings, saves and registry changes and is read and written. The system layer has C:\Windows, stub DLLs, fonts and the first registry, and is only read. Reading asks the container first; writing always goes to it; a deletion leaves a mark; each registry change is a record at the end of a log. D: is the program's folder, E: the folder it was started in, and F: to Y: are folders that the user picked.">
</picture>

## Find a program's files

In the menu with the program's name, choose **Show Files in Finder**. Or in Finder, press ⇧⌘G and paste:

```
~/Library/Application Support/Mast/Containers
```

| You look for | It is in the container under |
| --- | --- |
| Steam | `Program Files (x86)/Steam`, with games in `steamapps/common` |
| Most programs | `Program Files` or `Program Files (x86)` |
| Saved games and settings | `Users/User/Documents`, `Saved Games` or `AppData` |

A container's name is a long number. [The command `mast`](trouble.md) lists them with their programs, and says where one is:

```sh
mast containers
mast containers path ID
```

## The drives a program sees

| Drive | What it is |
| --- | --- |
| `C:` | Its container, with Windows' own files below it |
| `D:` | The folder that the program is in. For one in a folder of programs, as `Game/Binaries/Win64`, and for a game that GOG or Epic installed, it is the game's folder over that. For one in [a folder that you added](#a-game-with-several-programs) it is that folder. MetaTrader 5's is below it with its name, as `D:\MetaTrader 5` |
| `E:` | The folder that it was started in |
| `F:` to `Y:` | Folders you picked in a file dialog. The program keeps access to them |

Your other files aren't visible to it.

## A game with several programs

A portable game may have `Launcher.exe`, `bin/Game.exe` and `tools/Settings.exe`, each with a product name of its own. By themselves they get a container
each, and what one saves the others don't find. **Add the folder as one game:**

1. In Mast's app, on the page **Games** under **Other games**, choose **Add a game folder…** and pick the game's own folder.
2. Mast lists the programs in it, without running any. Setups and helpers are listed apart and stay off.
3. Choose what **Play** starts, and the container: a new one, or one that you have already. A program that needs them gets arguments and a folder to start in.

From then on:

- **Every program in the folder uses that container,** also one that you left off, and however you open it: in Finder, in the app, by its Mac app or with
  `mast run`. Each still starts as itself, with its own arguments; those of `mast run` come after them.
- **`D:` is the whole folder** for each of them. With [the sandbox](safety.md) they read and write that folder and nothing beside it, also not through a link in it.
- **Of folders in each other the innermost counts.** Folders are compared by what they are, so links and the size of letters make no difference.
- **Nothing is merged or deleted.** What a program kept in another container stays there. Take the game off the list, and each program has the container
  that it had before.
- **A folder that holds more than a game is refused:** your home and the folders right in it, Downloads, Documents, a whole drive.
- **If the folder was moved** or its drive is away, the game's page says so, and lets you show where the folder is now.

`mast folders` lists these folders with their containers. `mast folders check FOLDER` says whether a folder can be one.

## Good to know

- **A launcher and its games share one container.** What Steam installs is in Steam's.
- **A mod manager or mod launcher goes into its game's container.** Its installer looks for the game there. In the app, open the game's page: **Install into this game's
  container** is below **For mods and problems**. The page **Storage** has **Install into it** beside every container. In Terminal:
  `mast run --container ID Setup.exe`, with the ID that `mast containers` shows.
- **Updating Mast changes nothing in it.** Programs, logins and saved games stay.
- **Updating, moving or copying a game changes nothing either.** Which container it has is written down with its folder. A copy made by way of
  another computer may lose that.
- **All programs in a game's folder share one,** unless they say that they are another product. For those, [add the folder](#a-game-with-several-programs). Programs that lie loose in Downloads or on a disk have one each.
- **With a program's app in the Trash, Mast asks once** whether its container goes there too. Until you empty the Trash, you can put it back.
- **Deleting a container deletes all that is in it**, games and saves too. The program then starts afresh.
- **Many containers are normal.** Each installer or program that you open by itself gets one, so ten make ten. The app's page **Storage** lists them
  with their sizes, and moves one, or all empty ones, to the Trash.
- **DirectX, Visual C++, .NET, PhysX and OpenAL setups that you open by themselves help every program.** They share one container, `shared`. Each other
  program sees what is in its `Windows`, `Program Files` and `ProgramData` and in its registry for the whole machine, from its next start, and can't change it: what a
  program writes stays in its own container.
- **Only setups signed by their maker get there by themselves.** For one that Mast can't verify, as OpenAL's old one, it asks you.
- **A setup that a game or launcher runs** installs into that one's container. If the shared one has it already, it finds that and adds next to nothing.
- **Windows itself isn't in it.** That part is read-only and comes with Mast.

More: [Full Mast Specification, Containers](specification.md#3-containers).

---

← [Starting programs](launching.md) · [Docs](../README.md#docs) · Next: [Games and programs](games.md) →

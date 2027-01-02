# RYGAN

Our own operating system, built from scratch in C. What comes next is in [RYGAN OS plan 2.0](https://claude.ai/artifact/MQpmmAwdt7rsURfH6325MA), and [the first plan](https://claude.ai/artifact/6AiQooqmu3984DK7nTtYvL) tells how RYGAN got to 4.0.

**Where we are:** RYGAN 4.2. It runs in a VM, and also [on a real PC](#start-it-on-a-real-pc), from a USB stick. It starts with its own bootloaders, and shows its desktop. It builds all of itself, so you can [change RYGAN on RYGAN](#change-rygan-on-rygan), and then it [makes its own CD](#make-your-own-cd). It [gets its next version](#get-the-next-version) over the internet. It has a web browser of its own that shows websites the way they're meant to look, runs their JavaScript and logs in to them, also to your server's GUI, downloads files, installs programs from its store, runs several of them at once and has a website. Its editor turns code into programs with one key, in C or in [RYGAN's own language, Ry](#write-a-program-in-ry), so you can write your own apps right on RYGAN, or paste them from your PC. The icons on the desktop open the terminal, your files, the editor, the browser, the system monitor, the [settings](#make-it-yours), [Linux](#use-linux-programs) and your programs with a double-click. **Apps**, at the bottom left, has all of them, too. Drag a window by its bar, and close it with **[X]**.

## Set up the PC (once)

1. Open PowerShell as administrator, run `wsl --install -d Ubuntu`, then restart the PC. If Ubuntu isn't in the Start menu afterwards, run the same command again.
2. Open **Ubuntu** from the Start menu and choose a username and password.
3. In Ubuntu, install the tools, sign in to GitHub and download the code:

   ```bash
   sudo apt update && sudo apt install -y git gh make gcc curl python3 python3-yaml xorriso qemu-system-x86 musl-tools patch
   gh auth login -h github.com -p https -w
   gh repo clone Ryganlavalight/rygan-os
   ```

   The sign-in asks one question (press Enter for yes), then shows a code to type in at https://github.com/login/device.

## Build it

```bash
cd ~/rygan-os
git pull
make
make run
explorer.exe .
```

`git pull` gets the newest version, `make` builds `rygan.iso` and `make run` boots it in a window, with `disk.img` as its disk and with sound. Each new build moves to that disk first, and then RYGAN restarts once. RYGAN's website is at http://localhost:8080 then. `explorer.exe .` opens the folder in Windows, so you can get at the ISO.

## Write a program on the PC

Every `.c` file in `programs/` turns into a program. `programs/oops.c` is a short example, and `programs/rygan.h` has everything a program can ask RYGAN for. Its first line says what it does, for the store. Three of the programs, snake, oops and ai, are also on the ISO, and RYGAN copies them to a new disk.

RYGAN also runs programs that weren't made for it, as long as they only need a C library and the command line. Build them for Linux with `musl-gcc -static -no-pie`. They can also fill their window and use every key, like the editor nano does, or draw and play sound like Doom, which `doom/doom.c` connects to RYGAN. RYGAN's own browser, in `browser/`, is a program like that. The rules for `lua`, `python`, `adventure`, `nano` and `doom` in the `Makefile` are more examples, and `kernel/linux.c` says what's still missing: folders, threads and programs that start others.

## Set up the test VM on Proxmox (once)

1. Open the **local** storage, then **ISO Images**, then **Upload**, and pick `rygan.iso`.
2. Click **Create VM** and change only these settings:

   | Tab | Setting |
   | --- | --- |
   | General | Name: `rygan` |
   | OS | ISO image: `rygan.iso`. Guest OS type: **Other** |
   | Disks | Bus/Device: **IDE** and **0**. Disk size: 1 |
   | CPU | 1 core |
   | Memory | 512 |
   | Network | Model: **Intel E1000** |

3. Start the VM and open its **Console**.
4. Open the terminal, type `timezone`, find the line with your time and type that name, like `timezone central`. RYGAN remembers it, and it knows when summer time starts and ends. This needs the VM's option **Use local time for RTC** on **Default** or **No**.

If your VM doesn't have a disk yet, type `shutdown` in RYGAN's terminal. Then open the VM's **Hardware**, choose **Add** and **Hard Disk** and use the settings from the Disks row. RYGAN sets up a new, empty disk on its own the next time it starts, and never touches a disk with something else on it.

The first time that RYGAN starts, it copies itself from the CD to its disk, and doesn't need the CD after that. To take it out, open the VM's **Hardware**, then **CD/DVD Drive**, and pick **Do not use any media**. In the VM's **Options**, the **Boot Order** needs a check mark for the disk, `ide0`, and it should be the first in the list.

If your VM doesn't have a network card yet, type `shutdown` in RYGAN's terminal. Then open the VM's **Hardware**, choose **Add** and **Network Device**, and pick the model **Intel E1000**.

If you've built RYGAN yourself on your PC, upload `rygan.iso` again (it replaces the old one), pick it in the **CD/DVD Drive** if you've taken it out, type `shutdown` in RYGAN's terminal and start the VM again. RYGAN copies the new version to its disk and restarts by itself. `reboot` isn't enough, because the VM only opens the new file properly when it starts. If RYGAN doesn't answer, use **Stop** in Proxmox, not **Shutdown**: RYGAN can't hear that button yet.

RYGAN also works if the VM starts like a newer PC, with UEFI in place of a BIOS. Type `shutdown` in RYGAN's terminal, open the VM's **Hardware**, click twice on **BIOS** and pick **OVMF (UEFI)**. All files stay, and **SeaBIOS** switches back. With UEFI, RYGAN can't start from its disk alone yet, so the CD has to stay in the drive, and in the **Boot Order**, it needs a check mark, too. If Proxmox offers you an EFI disk, RYGAN doesn't need it.

## Get the next version

Type `update` in RYGAN's terminal. If there's a new RYGAN, it says what's new in it, downloads it and puts it on the disk. Then type `reboot` to start it. All of your files stay.

- The version before stays on the disk, too. If a new one doesn't start, start the VM again and press **2** in its console within 3 seconds. That starts the one before. **3** goes on with the CD.
- `update` also gets the newest version of each program that you've installed from the store.
- Without a disk, like from a USB stick, RYGAN only tells you that there's a new one.
- A new RYGAN is about 55 MB, and the disk needs room for it. If something breaks on the way, or the power goes off, the RYGAN that you have still starts. Then type `update` again.
- The CD can stay in the drive. RYGAN only takes a version from there again if you put in another CD. With UEFI, the CD even has to stay, and the small program on it that starts RYGAN stays the way it is.
- RYGAN itself only comes from [the store on GitHub](https://github.com/Ryganlavalight/rygan-apps), even if you use another store for your programs. To get it from somewhere else, type the address, like `update http://192.168.1.10:8000/`. Only do that if you trust whoever is behind it, because a new RYGAN can do everything with your files.

To bring out a new version, change `VERSION` and `WHATS_NEW` in `kernel/kernel.h`, run `make store`, and [put what's in `build/store` into the store](#use-the-network). `test-update.sh` tries all of this in two VMs.

## Start it on a real PC

The same `rygan.iso` also starts from a USB stick, on 64-bit PCs with UEFI. That's nearly every PC since about 2012. RYGAN leaves the disks that are in the PC alone, so what's on them stays as it is. Take the stick out, and the PC starts like before.

1. Take a USB stick with nothing important on it, because the next step erases it. The size doesn't matter.
2. Write `rygan.iso` to the stick with [balenaEtcher](https://etcher.balena.io). Copying the file onto it isn't enough. If Windows then wants to format the stick, click on **Cancel**.
3. Open the PC's firmware settings and switch off **Secure Boot**, because with that, a PC only starts what Microsoft has signed. To get there in Windows, hold **Shift** while you click on **Restart**. Then pick **Troubleshoot**, **Advanced options** and **UEFI Firmware Settings**.
4. Restart with the stick in the PC, and pick it in the boot menu. The key for that menu is often F12, F11, F8 or Esc, right after you turn the PC on. If the stick is there twice, take the line with **UEFI**. In Windows, holding **Shift** while you click on **Restart** and then **Use a device** works, too.

- **Before you switch off Secure Boot on a PC with Windows,** get its [BitLocker recovery key](https://aka.ms/myrecoverykey) and write it down. Windows may ask for it the next time it starts, and without it, nobody gets at the files on that PC any more. A PC without anything important on it is the best one to start with.
- USB keyboards and mice work as soon as you plug them in, also with a hub. So do the keyboards of most laptops, and the touchpads of many older ones. If a laptop's touchpad doesn't move the pointer, plug in a mouse. PCs from before about 2013 may only have the older kind of USB at some of their ports, so try the blue ones.
- RYGAN keeps your files in the memory there, and they're gone when you turn the PC off. It also doesn't know the network cards of real PCs yet.
- `hardware` shows what's in the PC and what's plugged in. That's what Claude needs to know to write the next drivers. If RYGAN doesn't find a keyboard, it shows that list by itself after a few seconds.
- On a very sharp screen, everything is two or three times as big, so that you can still read it.
- Windows sets the PC's clock to your own time and not to UTC. So on a PC that also has Windows, RYGAN's clock is right without a time zone.
- Sound comes out of the PC's own plugs and speakers, if it has the usual kind of sound chip, Intel HD Audio. It doesn't come out of a screen or a USB headset yet.
- `shutdown` turns the PC off. If something hangs, hold the power button for 5 seconds. That can't damage anything.

## Use the terminal

Type `help` to see all commands, and `help copy` to see what one of them does. If you know Linux, many of its names work, too, like `ls`, `cat`, `cp` or `grep`.

- **Tab** finishes what you type: a command, a file, a program or a time zone. If several things fit, it shows them all. What you see in grey is RYGAN's guess, and Tab takes that, too.
- **Up** and **Down** bring back what you typed before, even after a restart. The file `settings/history` has the last 50 lines. Delete it, and RYGAN forgets them.
- The mouse wheel, **Page Up** and **Page Down** show what has scrolled away.
- `do morning` runs the commands that are in the file `morning`, one in each line.

These keys work everywhere:

| Keys | What they do |
| --- | --- |
| Ctrl+A | Select everything |
| Ctrl+C, Ctrl+V | Copy what's selected, and paste it |
| Alt+1 to Alt+5 | Open an app from the menu, or bring it to the front |
| Alt+0 | Open **Settings** |
| Alt+6 to Alt+9 | Bring a program to the front |
| Alt+X | Close the window |
| Alt+Left, Alt+Right | Let the window fill the left or the right half of the screen |
| Alt+Up, Alt+Down | Let it fill the whole screen, or put it back to where it was |

In the terminal, Ctrl+C stops a command if nothing is selected. `keys` lists all shortcuts. Alt+Tab, Alt+F4 and Ctrl+W are missing because your own PC keeps those for itself.

## Make it yours

![RYGAN's desktop with someone's own picture, and icons in new places](screenshots/desktop.png)

**Settings** changes how RYGAN looks, and its clock. Click on what you want, or use Tab, the arrow keys and Enter. RYGAN remembers all of it.

- **Your own picture as the background:** get a picture onto RYGAN first, [from your PC](#send-code-and-files-from-your-pc) or with the browser. Then click on **Your own picture...**, and click twice on it in the list. It can be a JPEG, PNG, GIF or WebP file. iPhones often take photos as HEIC, and RYGAN can't read those, so turn them into JPEG before.
- The picture fills the screen, and what doesn't fit is cut off at the edges. RYGAN keeps a copy in the size of your screen, in the file `settings/background`. So you can delete the picture, and the background stays. **RYGAN's name** brings back the usual one.
- **Colors:** one is for the desktop, with RYGAN's name and the icons. The other one is for the window at the front, the taskbar and the menu.
- **Time zone:** click on the line with your time. `timezone` in the terminal does the same, and also takes what isn't in the list, like `timezone +5:45`.

- **Windows of any size:** drag a window by one of its edges or corners. The pointer shows two arrows there. That works for the terminal, **Files**, the editor, the browser and programs that print text. **Settings**, the system monitor and games keep their size.
- **Two windows side by side:** drag a window by its bar to the left or right edge of the screen, and it fills that half. At the top edge, it fills the whole screen, like with **[ ]**. Drag it away from there, and it's as big as before.
- **Icons:** drag them to where you want them. They stay there, also after a restart, and a new program takes the first free place. If you drop one on another one, the two swap. To get the usual order back, delete the file `settings/icons` and restart.
- Any key or click skips what RYGAN shows when it starts.

A picture can be broken on purpose, to get at the computer that opens it. So the browser's program reads it, without a window and walled off from everything else, and the kernel only gets the finished dots.

## Use your files

- **Files** shows what's on RYGAN's disk. Click on something to pick it, and click again to open it: a folder, a text in the editor, or a program. The buttons at the top make, rename, copy, move (**Cut**, then **Paste** in another folder) and delete.
- **Editor** changes text files up to 64 KB, and saves by itself. It starts with your notes, in the file `notes`. Drag over text to select it. Ctrl+C copies, Ctrl+X cuts, Ctrl+V pastes, Ctrl+A selects everything and Ctrl+Z takes the last change back. Code has colors, and [F5 runs it](#write-a-program-in-ry).
- **Photos:** click twice on a JPEG, PNG, GIF, WebP or BMP file. The arrow keys, or the buttons below the picture, go through all pictures in that folder. Photos from a phone are the right way up.
- **Songs:** click twice on an MP3, FLAC or WAV file. Space stops the song and goes on with it, **Up** and **Down** change how loud it is, and **Left** and **Right** go to the other songs in that folder. After a song comes the next one. You can do something else in the meantime, and several programs can play at once. In a VM on Proxmox you don't hear anything, because its console in the browser has no sound. `make run` has it.
- In the terminal, `open photos/cat.jpg` does the same as two clicks. To get photos and songs onto RYGAN, [send them from your PC](#send-code-and-files-from-your-pc).
- RYGAN's font is the one from the first PCs. It has letters like é, and characters like ½ and →, but not all that there are. The others look like a `?`, and stay in the file as they are.
- In the terminal and in the browser, drag over text and press Ctrl+C to copy it. In the terminal, Ctrl+V pastes one line.
- A name can have about 100 characters, together with the folders it's in. There can be 4096 files and folders. What you delete goes into the trash, and comes back from there with `restore` or the button **Trash**.
- RYGAN itself is in the folder `rygan`, with a folder for each version. You can look at everything in there and copy it, but only an update or `build` changes it.
- To make room for that many, RYGAN 2.2 changes the list of files on disks from before. Older versions then say that something else is on the disk and leave it alone.

## Run programs

- **Apps** shows all programs that are on the disk, also those that you wrote. In the terminal, `run snake` opens one, and `snake` alone does, too. Up to 4 can run at once. **[X]** ends a program. Esc does too, or Ctrl+C for programs like Lua that may need Esc themselves. Programs that fill their window, like nano, say which key ends them.
- **Play:** the store has `doom`, `snake`, `blocks`, `2048`, `guess` and `adventure`, and [`chat`](#talk-to-other-rygans) has a game for two RYGANs. The adventure keeps your game if you give it a name, like `run adventure -a mygame`. The same line goes on with it later.
- **Doom:** `install doom`, then `run doom`. The arrow keys walk and turn, Ctrl shoots, the space bar opens doors, Shift runs, `,` and `.` go sideways, 1 to 7 choose a weapon and Tab shows the map. Esc opens the menu, where you save and load your game and change how loud it is. The levels are those of [Freedoom](https://freedoom.github.io), because everyone may pass them on. If you have the game from 1993, copy its file to RYGAN and type `run doom doom.wad`.
- **Write your own:** `install python`, then make a file like `hello.py` in the Files app and type `print("Hello, I'm", 6 * 7)` in the editor. `run python hello.py` runs it. `run python` alone lets you try things line by line. `js` for JavaScript and `lua` work the same way. The Python is a small one, [MicroPython](https://docs.micropython.org/en/latest/), so it doesn't have all the modules of the big one.
- **Use the editor of most Linux PCs:** `install nano`, and then `nano hello` opens the file `hello` or starts a new one. Ctrl+O and Enter save it, and Ctrl+X closes nano. At the bottom, you see more keys. There, `^` means Ctrl, and `M-` means Alt, or Esc before the key. Ctrl+Shift+V pastes. In Proxmox's console, Ctrl+W closes your browser's tab, so search with Ctrl+Q there. Save before you close the window with **[X]** or Alt+X, because nano can't ask you then. What wasn't saved is in `hello.save` afterwards.
- A program only gets at the files that you name behind it. So `run lua game.lua scores` lets the game use the file `scores`, but no others, except for what it keeps in a folder of its own, like `saves/lua`. Doom's saved games are in `saves/doom`. A name that you type in its window counts, too, like when nano asks you where to save.

## Use Linux programs

**Apps**, then **Linux** opens a window where you type Linux commands, like in Ubuntu on your PC. The programs in there come from [Alpine Linux](https://alpinelinux.org), a small Linux, and run without any change. The first time, RYGAN needs a few seconds to unpack them. Each click on **Linux** opens another window, and `exit` closes one.

- **Try it:** `ls -l /bin | head` shows a few of its more than 300 commands, and `top` what's running. Ctrl+C stops a program, Ctrl+L clears the window, the arrow up brings back older commands, and Tab finishes a name that you started.
- **Your files:** Linux programs only see the folder `linux`, and take it for the whole disk. You start in `linux/root`. To give them a file, copy it in there with the Files app or send it there from your PC. What they make stays there, too. If something in there breaks, close its windows and delete the folder `linux` in the Files app. The next Linux window starts with a new one.
- **Install more:** `apk add htop` gets a program from Alpine's store, and `htop` starts it. `apk update` gets the newest list first, `apk search editor` finds others, and [Alpine's website](https://pkgs.alpinelinux.org/packages?branch=v3.25&arch=x86_64) lists them all.
- **Log in to your server:** `ssh root@192.168.1.50` opens the console of your Proxmox server, with its own address in there. The first time, RYGAN gets ssh from Alpine, and ssh asks if you trust that server: type `yes`. `exit` brings you back.
- **The full Python:** `apk add python3 py3-pip`, then `pip install requests`. Put a program like `hello.py` into the folder `linux/root`, and run it with `python3 hello.py`. Packages like `numpy` need a processor with SSE4.2. In Proxmox, that's the type `x86-64-v2-AES`, which is the usual one, or `host`.
- **git:** `apk add git`, and then `git clone` and the address of a project.
- If you close the window with **[X]**, its programs get 3 seconds to save. nano puts what you haven't saved into a file like `notes.save`.
- **What doesn't work:** programs that open windows of their own, and servers that others should reach. All programs in there together can use what's left of the memory, so give the VM 2 GB for bigger ones.

`test-linux.sh` runs many commands in there and compares them with what a real Linux prints. `test-alpine.sh` gets programs from Alpine's store, so it needs the internet.

## Run programs without a window

`background python log.py diary` starts a program without a window, and the terminal goes on right away. Nobody can type into it. What it prints goes into a file in the folder `output`, and RYGAN says which one.

`schedule` starts programs by itself, as long as RYGAN is running:

| You type | When it starts |
| --- | --- |
| `schedule hour python log.py diary` | At the start of every hour |
| `schedule 10min python log.py diary` | Every 10 minutes |
| `schedule 7:30pm python log.py diary` | Every day at that time |
| `schedule start python log.py diary` | Each time that RYGAN starts |

- To try it, put these three lines into the file `log.py`. They write the time into the file that you name behind it:

  ```python
  import sys, time
  with open(sys.argv[1], "a") as file:
      file.write("It's %02d:%02d\n" % time.localtime()[3:5])
  ```

- `schedule` alone lists them with their numbers, and `schedule remove 2` takes out number 2. The list is in the file `settings/schedule`.
- `running` shows these programs, too, and `stop python` ends one. Up to 11 can run like this at once, next to the 4 with a window.
- If a program is still running when its time comes again, RYGAN lets it finish and doesn't start a second one.
- The file in `output` has what the program printed the last time, and RYGAN saves it every 10 seconds while the program runs. If it's more than 1 MB, the oldest part goes.
- The times are those of RYGAN's clock. So set your time zone first, with `timezone`.

## Send code and files from your PC

1. Type `pc` in RYGAN's terminal. It shows an address, like `http://192.168.1.50/pc`, and a code.
2. Open that address in a browser on your PC or phone, and type the code.
3. Paste your code, give it a name like `hello.c` and click **Save on RYGAN**. Or drop files anywhere on the page.

- The page lists RYGAN's files, too. **Download** gets one onto your PC, and **Open** puts a text into the box, so you can change it and save it again.
- The page stays open until RYGAN restarts, or until you type `pc off`. After 10 wrong codes it closes by itself, and `pc` shows a new code then.
- What you send isn't encrypted. So someone who listens in on your network could read it, and the code as well. Use the page at home, not in a public network.
- With `make run`, the address is http://localhost:8080/pc.

## Get files back

- **The trash:** what you delete goes there first. In the Files app, click on **Trash**, on what you want, and on **Get it back**. In the terminal, `trash` shows what's in there, and `restore shopping` gets something back. **Empty the trash**, or `trash empty`, deletes it for good.
- **Older versions:** when a file changes, RYGAN keeps what was in it before. Click on a file in the Files app, and then on **Older versions**. In the terminal, `older shopping` lists them, and `older shopping 1` brings back the newest one. What's in the file now becomes an older version then, so you can also change your mind.
- RYGAN keeps up to 10 versions of each file. While you type, it only keeps one every 10 minutes. Programs, RYGAN's own settings and files with very long names (more than 79 letters with their folders) have none.
- If the disk gets full, the oldest versions make way, and then what has been in the trash for the longest time. So it's no place for something that you need. An older RYGAN, which you can still start, doesn't know the trash and deletes for good.
- **A backup on your PC:** type `pc`, or click on **Save everything on your PC** in the Files app, and open that page on your PC. **Save all files on this PC** gets one ZIP file with all of them. To put them back, also on another RYGAN, pick that ZIP on the same page. Close the Linux window before both of these. Your logins on websites aren't in it, because whoever has those can be you there.

## Lock the disk with a password

1. Save your files on your PC first, because nobody can get them back if you forget the password. Write it down, too.
2. Type `lock` in the terminal, and a password with at least 8 letters, twice. A few words that you can remember are best.
3. Go on with your work. RYGAN encrypts the disk in the background, and `lock` shows how far it is. If you turn RYGAN off meanwhile, or the power goes off, it goes on the next time.

- From then on, RYGAN asks for the password each time it starts. After a new version moves to the disk, it restarts and asks once more.
- Someone who takes the disk, or the VM's disk file, only sees noise. What they can still see is RYGAN itself, because the PC has to start that before you can type anything, and how big the disk is. Until all of the disk is done, the rest is readable, too.
- The lock is for when RYGAN is off. While it runs, whoever sits in front of it can open your files.
- `lock new` changes the password, and `lock off` takes the lock away.
- RYGAN 4.2 and older ones don't know the lock. If you start one of those from the list, it says that something else is on the disk, and leaves it alone.

## Write a program in Ry

Ry is RYGAN's own programming language. It's made of plain English words, so it's the easiest way to write a program. Type `learn` in the terminal: the first of six short lessons opens in the editor, and **F5** runs it. `learn 2` opens the next one. They go from saying hello to an app with buttons and a game, and you can change everything in them. Delete one, and `learn` brings back the original.

To start your own, make a file with a name that ends with `.ry`, like `hello.ry`:

```
name = ask("What's your name? ")
repeat 3 times
    say "Hello, {name}!"
end
```

F5 in the editor or `run hello.ry` in the terminal turns it into a program and starts it. From then on, it's in **Apps**, too. If something is wrong, Ry says in plain words what it is, and the editor goes to that line.

**What each line can do**

| You write | What it does |
| --- | --- |
| `say "Hi", 6 * 7` | Prints something. What's between `{` and `}` in a text gets filled in, like `"Hello, {name}"`. |
| `score = 5` | Gives something a name. To change it, do the same again, like `score = score + 1`. |
| `if score > 10` ... `else if score = 5` ... `else` ... `end` | Decides. You can leave out both parts with `else`. |
| `repeat 5 times` ... `end` | Does something again. `repeat while lives > 0` goes on as long as that's true, and `repeat` alone goes on forever. |
| `for i from 1 to 10` ... `end` | Counts. `for i from 10 to 1 by -1` counts down. |
| `for each name in names` ... `end` | Goes through a list, or through the letters of a text. |
| `stop`, `skip` | Leaves a loop, or goes on with its next round. |
| `function double(x)` ... `return x * 2` ... `end` | Teaches Ry a new word. After that, `double(4)` is 8. |
| `add "milk" to shopping` | Puts something at the end of a list. |
| `remove item 2 from shopping` | Takes something out of a list. |
| `# like this` | Is only for people. Ry skips it. |

**What it can work with**

- Numbers like `5` or `2.5`, texts like `"milk"`, lists like `["milk", "bread"]`, `yes` and `no`, and `nothing`.
- `+ - * /` calculate, and `7 mod 2` is what's left after dividing. `+` also puts texts together, and lists.
- `= != < > <= >=` compare, and so do `is` and `is not`. `"milk" in shopping` finds out whether it's in there. `and`, `or` and `not` combine all that.
- `shopping[1]` is the first thing in a list, and `shopping[1] = "tea"` changes it. `name[1]` is the first letter of a text.
- Capitals don't matter in Ry's words and in your names. The spaces at the start of a line don't matter either.
- A name that gets its value outside of all functions is there for the whole program. All others in a function are only for that function.

**The words that Ry knows**

Behind these, the values go in `( )`. If the word is at the start of a line, you can leave those out, like `wait 2`.

| For | Words |
| --- | --- |
| Talking | `say`, `ask("Name? ")`, `ask_number("Age? ")`, which asks again until it gets a number, and `words()`, a list of what you typed behind the program's name |
| Numbers | `round(x)`, `round(x, 2)`, `round_up(x)`, `round_down(x)`, `decimals(7.5, 2)`, which is the text `7.50`, `random(1, 6)`, `min(a, b)`, `max(a, b)`, `abs(x)`, `root(x)`, `power(2, 10)`, and `sin(x)` and `cos(x)` of degrees |
| Texts | `length(t)`, `upper(t)`, `lower(t)`, `trim(t)`, `part(t, 2, 4)`, `find(t, "a")`, `replace(t, "a", "b")`, `split(t, ",")`, `reverse(t)`, `text(5)`, and `number("5")`, which is `nothing` if that's no number |
| Lists | `length(l)`, `sort(l)`, `reverse(l)`, `join(l, ", ")`, `part(l, 2, 4)`, `find(l, "milk")`, `random(l)`, `min(l)`, `max(l)`, `copy(l)` |
| Time | `wait 0.5`, `time()`, `date()`, `weekday()`, and `seconds()` to measure how long something takes |
| Files | `read_file("diary")`, which is `nothing` if there's no such file, `write_file "diary", t`, `add_to_file "diary", t` |
| Windows | `window "My app", 40, 12` opens one that's 40 letters wide and 12 lines high. `columns()` and `rows()` are its size, and `clear` empties it. |
| Drawing | `put 3, 2, "Hi", yellow` writes at column 3 in line 2, and another color behind that is for the background. `fill 1, 1, 10, 3, blue` colors a part that's 10 wide and 3 high. |
| Buttons | `button 3, 4, 12, 3, "More", green` puts one at column 3 and line 4 that's 12 wide and 3 high. |
| Keys and the mouse | `wait_key()` waits for a key, and `key()` doesn't: it's `nothing` if there's none. Both give you a letter, a name like `"up"`, `"enter"`, `"space"` or `"esc"`, or the words on a button that someone has clicked on. Anywhere else, it's `"click"`, and `mouse_column()` and `mouse_row()` say where. `held("left")` finds out whether a key is down right now. |
| Sound | `sound 440, 0.5` plays a tone for half a second. 880 is higher, and 220 is lower. |
| Colors | `black`, `dark`, `dim`, `grey`, `white`, `green`, `lit`, `red`, `yellow`, `blue`, `purple`, `cyan`, `orange`, `pink`, `brown`, or your own with `color(255, 128, 0)` |

- A list has only one place in the memory, also with two names: after `b = a`, a change in `b` is in `a`, too. `b = copy(a)` makes a second one.
- Like all programs, one in Ry only gets at the files that you name behind it, like `run diary.ry diary`, and at a folder of its own. For `game.ry`, that's `saves/game`, so `write_file "saves/game/best", points` always works.
- Esc ends a program, except if it uses `held()`. Those need a way out of their own, or **[X]**.
- A program in Ry is one file, and there are no folders, no network and no single dots to draw yet.

RYGAN's compiler turns Ry into C first, in `compiler/ry.c`, and then into a real program. What's in `programs/ry.h` goes into each one. `test-ry.sh` tries all of it.

## Write a program in C

RYGAN also turns C code into programs. C is the language that RYGAN itself is written in.

1. Make a file like `hello.c` in the Files app, and type this in the editor. Or copy it, and paste it on the page for your PC:

   ```c
   #include <stdio.h>

   int main(void) {
       char name[50];
       printf("Your name? ");
       scanf("%49s", name);
       for (int i = 1; i <= 5; i++)
           printf("%d. Hello, %s!\n", i, name);
   }
   ```

2. Press **F5** in the editor, or click on **Run (F5)** at the bottom right. RYGAN saves and compiles the code, and your program opens in a window of its own.
3. If something is wrong with the code, the editor goes to that line and says what it is. Correct it, and press F5 again. To see this, leave out a `;` at the end of a line.

- A program can use the standard C library, except for folders, threads and starting other programs. It only gets at the files that you name behind it when you run it, like all programs.
- `run hello.c` in the terminal does the same as F5. `run hello` starts the program again as it was the last time.
- F5 only takes the file that's in the editor. If your code is in several files, name them all in the terminal, like `compile game.c map.c`. The program is named after the first one, so `run game` starts it.
- The compiler is Tiny C, a program by others, and `compiler/licenses.txt` says by whom. On RYGAN, it's in the folder of the version that runs, like `rygan/5.0/compiler`.

## Make an app

With `#include "rygan.h"`, your program can have a window of its own, with buttons and the mouse. This one counts your clicks:

```c
#include <stdio.h>
#include "rygan.h"

int main(void) {
    int count = 0;
    window("Counter", 24, 7);
    button(0, 4, 24, 3, "Click me", 'c', GREEN);
    for (;;) {
        char text[24];
        sprintf(text, "%d clicks", count);
        put_text(8, 1, text, WHITE, BLACK);
        if (wait_key() == 'c')
            count++;
    }
}
```

- `window` takes a name, and how many characters fit next to each other and below each other.
- `button` takes its place, its size, its text, a key and a color. A click on it is the same as pressing that key. The place at the top left is `0, 0`.
- After a click anywhere else, `wait_key()` returns `KEY_CLICK`, and `mouse_column` and `mouse_row` say where it was. While someone drags the mouse, it returns `KEY_DRAG`.
- `draw_dots(x, y, dots, 100, 50)` draws a picture that is 100 dots wide and 50 high. `dots` is a list of colors like `0xff8800`, row by row. A character is 8 dots wide and 16 high.
- `is_held(KEY_LEFT)` tells whether a key is down right now, for games. After that, Esc is a key like all others for your program.
- `play_sound(samples, count)` plays sound: two numbers from -32768 to 32767 for each sample, one for the left and one for the right, and 44,100 samples a second. It returns how many of them there was room for, so that you can send the others later.
- The file `rygan.h` has the rest. On RYGAN, it's in the compiler's folder, like `rygan/5.0/compiler/include/rygan.h`. If you use other `#include` lines, that one has to be the last.
- [A calculator](compiler/calculator.c) is a bigger example. `programs/` has the games from the store. They work without the C library, so they are much smaller.
- To take an app out of the menu, delete its program in the Files app. It goes into the trash.

## Ask the AI, and let it write apps

The app **AI** answers questions, explains errors and writes apps for you. The AI itself runs on your own server, in the free program [Ollama](https://ollama.com). RYGAN only lets this app reach computers at your home, so what you type stays there.

Set up your server once. In Proxmox, a container or a VM of its own with Ubuntu or Debian is a good place, with 4 CPU cores or more, 10 GB of memory and 20 GB of disk. In its console, as root:

```bash
apt update && apt install -y curl zstd
curl -fsSL https://ollama.com/install.sh | sh
mkdir -p /etc/systemd/system/ollama.service.d
printf '[Service]\nEnvironment="OLLAMA_HOST=0.0.0.0"\n' > /etc/systemd/system/ollama.service.d/home.conf
systemctl daemon-reload && systemctl restart ollama
ollama pull qwen2.5-coder:7b
hostname -I
```

The two lines in the middle let other computers in your home talk to Ollama. It has no password, so everyone on your network can use it then. Don't open its port to the internet. `ollama pull` gets an AI model, and the last line shows the server's address.

Then open **AI** on RYGAN and type that address, like `192.168.1.50`. RYGAN remembers it.

- **Ask:** type a question and press Enter. In the terminal, `ai why is the sky blue` does the same. The AI remembers what you said before, until you click on **New chat**.
- **Make an app:** type `make me a tip calculator`, in the app or in the terminal. The AI writes the code, and RYGAN's compiler makes a program from it. If there's a mistake in it, or if it crashes right away, the AI tries again, up to 5 times. Then the app opens in a window of its own. It's in **Apps** from then on, and its code is in a file like `tip-calculator.c`. It never takes the place of a file or a program that you have already.
- **Change it:** `make the buttons blue`, `change the title` or `fix it` is about the app that the AI made last, with what you've changed in its code yourself.
- **Explain an error:** if your C code has a mistake, or a program has crashed, click on **Explain error**, or type `ai explain` in the terminal. The AI gets the code around the mistake, too.
- **Take another model:** a click on the green name takes the next one that your server has. Bigger models write better apps, but they need more memory and take longer. `qwen2.5-coder:7b` is made for code. It's a download of 4.7 GB and needs about 7 GB of memory. With less, `qwen2.5-coder:3b` is the smaller one. Without a graphics card, an app can take several minutes.
- Ctrl+C copies the last answer. **Stop** ends one that takes too long. To use another server, type `server` and its address.
- The AI can be wrong. What it writes runs like any other program, so it can't get at your files.

`test-ai.sh` tries all of this with a stand-in for Ollama.

## Change RYGAN on RYGAN

The CD has the code of all of RYGAN, too, and RYGAN can build itself from that.

1. Type `build` in the terminal. The first time, that copies our own code to the folder `code/5.0`. It's your copy, so you can change everything in there. The editor opens with one of the files, `kernel/main.c`.
2. Line 6 has the words that RYGAN greets you with. Change what's between the quotes.
3. Press **F5** in the editor, or click on **Build (F5)** at the bottom right. If something is wrong with the code, the editor goes to that line and says what it is.
4. Type `reboot` in the terminal. RYGAN starts again, and greets you with your words at the top of the terminal.

From then on, your own RYGAN is number 1 in the menu at the start, and the one from the CD is number 2. If yours doesn't work, start the VM again and press **2** in its console within 3 seconds. Correct the code there, and type `build` again.

- `build` only makes a new kernel. That's the part of RYGAN that runs everything else: the desktop, the files, the network and your programs. All other parts stay as they are.
- `build all` makes everything new: the C library, the compiler, the encryption, the kernel, the bootloader and the browser. F5 does that, too, if the file in the editor belongs to one of the other parts, like `browser/start.html`, the browser's start page.
- Restart after `build all` and type it again. Then the RYGAN that RYGAN has built builds itself, and it says whether the result is exactly the same.
- The browser that RYGAN builds needs two to three times as long for the scripts of websites, because RYGAN's compiler is quick, but doesn't look for the quickest way to do something. It also doesn't offer scripts the new date functions with the name Temporal. Websites bring their own if those are missing.
- `build undo` goes back to the RYGAN from the CD for good, and deletes the one that you built. Your code stays.
- To get a file back as it was, delete yours and type `build`. That copies it again.
- All files in `kernel` and `browser` that end with `.c` become a part of RYGAN, also those that you add.
- What others wrote is in one file, `rygan/5.0/libraries.tar`: the C library, most of the compiler, the encryption, and what runs scripts and reads pictures and fonts. RYGAN builds that, too, but you can't change it there.
- Your own RYGAN can do everything, so a mistake in `files.c` or `disk.c` could damage what's on the disk. Get the files that you need [onto your PC](#send-code-and-files-from-your-pc) before you change those two.
- When a newer version comes from a CD, it becomes number 1, and the one that was running becomes number 2. The new one has its own code, in its own folder. So if you want your changes in there, too, make them again.

On the PC, `make` uses the same code, but another compiler, `gcc`. RYGAN's own one is [Tiny C](https://bellard.org/tcc/), with a few changes in `compiler/tcc.patch`, and `compiler/build.c` tells it what to do. So everything that belongs to RYGAN has to work with both.

## Make your own CD

RYGAN puts itself on a CD, with everything that you've changed, and a new VM starts from that. No PC has to build anything.

1. Type `build cd` in the terminal. That builds all of RYGAN from your code, puts it on a CD and shows you an address, like `http://192.168.1.50/my-rygan.iso`. The RYGAN that you're using stays as it is.
2. In Proxmox, open the **local** storage, then **ISO Images**, then **Download from URL**. Type that address at **URL**, click on **Query URL** and then on **Download**. Or open the address in your PC's browser, and upload the file like any other ISO. If the browser warns you, keep the file: it only means that RYGAN's website has no https.
3. Click **Create VM** and use [the same settings as for the first one](#set-up-the-test-vm-on-proxmox-once), but another name, like `rygan2`, and `my-rygan.iso` as the ISO image.
4. Start the new VM. It greets you with your words, copies itself to its own disk, and doesn't need the CD after that.

Or write `my-rygan.iso` to a USB stick, and [start a real PC from it](#start-it-on-a-real-pc).

- Your code is on the CD, too: all files in your folder, like `code/5.0`. So the new RYGAN can build itself, and make the next CD. Your other files and the programs that you've installed aren't on it.
- Everyone on your network can download the CD while it's on RYGAN's website. `delete web/my-rygan.iso` takes it off.
- To give your RYGAN a version of its own, change the 5.0 in `#define VERSION "5.0"` in `kernel/kernel.h`. It can have up to 7 characters. Then the menu at the start shows it, too.
- Proxmox doesn't replace a file when it downloads one. So before you get your next CD, remove the old `my-rygan.iso` there, or type another name at **File name**.
- This needs at least 256 MB of memory, and about 50 MB of room on RYGAN's disk.

## Browse the web

**Apps**, then **Browser** opens RYGAN's own web browser. Click on the row at the top, type an address like `example.com`, and press Enter. If you type anything else, like `black cat`, DuckDuckGo searches the web for it. Sometimes it first asks you to click on a few pictures, to be sure that you're human.

- The window fills the screen. **[-]** in its bar makes it smaller, and **[ ]** lets it fill the screen again.
- The arrows at the top go back and forward, and Backspace goes back, too. F5 loads the page again. The wheel, the arrow keys, Page Up, Page Down, Home and End move the page, and Esc stops one that takes too long. Ctrl+L lets you type a new address.
- `browse example.com` in the terminal opens the browser with that page.
- The browser goes for https, but for addresses that are only numbers, like `192.168.1.10`, it takes http. Type `https://` or `http://` before an address if you want the other one.
- It shows pages with their own colors, fonts, columns, menus and icons, with emojis in color, and with their pictures (JPEG, PNG, GIF, WebP and SVG).
- Pages can run their own programs, in JavaScript. So menus open, more shows up while you scroll, and websites work that are empty without it, like [crates.io](https://crates.io). A page only gets at what belongs to its own website, never at your files, and pages from the internet can't reach the other computers in your home.
- If a program in a page never ends, RYGAN stops it after 10 seconds and says so at the bottom. The rest of the page still works, and F5 loads it again.
- Fields, checkboxes, lists and buttons work, so you can search on a website or log in to one. Click into a field and type, and press Enter to send it off. Tab goes on to the next field, button or link, and Shift+Tab back. The keys from the editor work in fields, too: Ctrl+A, Ctrl+C, Ctrl+X, Ctrl+V, and Shift with the arrow keys to select. A date goes in like `12/31/2026`.
- Your server's GUI works, too. Type its address, like `192.168.1.10:8080`, and log in. In its terminal, Ctrl+Shift+C copies and Ctrl+Shift+V pastes, because Ctrl+C stops a command there.
- A page can open another window, but only when you click on something, like **New** in that terminal. RYGAN runs up to four programs at a time, and each window of the browser counts as one.
- To send a file to a website, click on its button for that, like **Choose File** or **Upload**. The Files app opens, and there you click twice on the file. The website only gets that one, and doesn't get to know what else is on the disk. One file can be up to 32 MB.
- What isn't a page, like a ZIP file, goes into the folder `downloads`, and never over another file: a second `film.zip` becomes `film-2.zip`. At the bottom, you see how much of it is there, and a click on its ✕ stops it. Ctrl+S saves the page, text or picture that you see. A file has to fit into the VM's memory. Nothing gets saved without a click or a key from you.
- Websites use cookies to know that it's still you. RYGAN keeps those that should last in the file `settings/cookies`, and a website only gets its own. `delete settings/cookies` logs you out everywhere. What else a website wants to remember, like your settings there, is in a file of its own in `settings/websites`.
- Videos, sound in web pages, 3D and games that draw their own pictures don't work yet. Nothing slides or fades either: a menu that would slide open is just there. Some websites first check whether you're a robot, and they may turn away a browser that they don't know.

The browser is a program of its own. RYGAN keeps it away from your files and from everything else, because nobody knows what's in a web page. What runs the scripts, what reads the pictures and the fonts themselves come from others, `browser/licenses.txt` says from whom.

`test-pages.sh` compares the browser with Chromium: where it puts things, for the pages in `test-pages/`, and what scripts find out, for those in `test-scripts/`. To add a page there, run `test-pages.js` with it.

## Use the network

RYGAN gets its address from your router. Type `network` to see it.

- **Download a file:** `get https://example.com page` saves that page in the file `page`. With `https`, RYGAN checks that it's really that website, and stops if not. That needs the right date on the VM's clock.
- **Use the store:** `store` lists its programs, `install guess` gets one, and `run guess` starts it. `update` gets the newest version of those you have, and [of RYGAN itself](#get-the-next-version). `remove guess` deletes one. The store is the public repository [rygan-apps](https://github.com/Ryganlavalight/rygan-apps). To put in what's new, run `make store`, copy everything from `build/store` there, delete the RYGAN from before and push it to `main`. GitHub can take 5 minutes to pass it on.
- **Make a store of your own:** put the files from `build/store` on any website, and type `write store-address http://192.168.1.10:8000/` with its address. `delete store-address` goes back to the usual one.
- **Install a program from anywhere else:** `install http://192.168.1.10:8000/snake` downloads it. If the store has another program with that name, `update` replaces it. Only install programs from people you trust. RYGAN keeps them away from the files that you don't name, but only https protects them on their way to you.
- **Show a website:** open RYGAN's address in a browser. To put your own page there, make a folder `web` with a file `index.html` in it, and open that in the editor. Or save it from your PC with the name `web/index.html`. Everyone on your network can see the files in `web`, and no others. A page can also [come from a program](#let-your-website-run-programs).

### Let your website run programs

A program can make a page of your website, each time that someone opens it. The store has one: a guest book.

1. Type `install guestbook`.
2. Type `page guestbook guestbook guests`. The first word is the page's name, then comes the program, and then its file for the entries.
3. Open the address that RYGAN shows, on your phone or PC in the same network, and sign. What everyone wrote is also in the file `guests`.

- Your own program only has to print the page. What someone typed into a form, or what's behind a `?` in the address, comes in as if it was typed, like `name=Ann&text=Hi`. This one, in the file `hello.py`, is a page after `page hello python hello.py`:

  ```python
  import time
  print("<h1>Hello!</h1> It's %02d:%02d on RYGAN." % time.localtime()[3:5])
  ```

- If what it prints starts with `<`, it's a web page, and else it's plain text.
- Someone else's words can be a part of a web page, or a script. So change each `<` in them to `&lt;` before you print them, as `programs/guestbook.c` does.
- `page` alone lists the pages, and `page remove hello` takes one off.
- These programs run one after the other, and RYGAN ends one that takes longer than 10 seconds. Someone can send up to 64 KB.

### Use the terminal on your phone

1. Type `phone` in RYGAN's terminal, and choose a password with at least 8 characters.
2. Open the address that it shows on your phone, which has to be in the same network, and type the password.

- The page shows the same terminal as RYGAN's own screen. **Stop** stops a command, like Esc. Letters like é are missing there, and programs that open a window only show it on RYGAN's own screen.
- It stays open, also after a restart. `phone off` closes it, and `phone new` is for another password. Both also lock out whoever is in there.
- After 10 wrong passwords, everyone has to wait for a minute.
- Whoever knows the password can do everything on RYGAN, and what you type isn't encrypted. So only use it at home, take a password that you don't use anywhere else, and never make it reachable from the internet.

The encryption is the one part of the kernel that isn't ours: it's [BearSSL](https://bearssl.org), because home-made encryption is rarely safe. `kernel/roots.h` lists the authorities that vouch for websites. The top of `roots.py` says how to renew it, about once a year.

## Talk to other RYGANs

RYGANs in the same home find each other by themselves, like two VMs on your Proxmox. `network` lists the others, and `name kitchen` gives the one that you're at a name.

Type `install chat` on both, and open **Chat** from **Apps**. Click on another RYGAN at the left, type something and press Enter.

- **Send a file:** click on **Send a file**, and then twice on the file. The other RYGAN shows its name and a button to get it. It goes into the folder `downloads` there, and never over another file.
- **Play four in a row:** click on **Play**. The other one begins. Click on a column to drop a piece in there. Whoever has four next to each other first, in any direction, wins.
- **Without the mouse:** the Up and Down keys pick a RYGAN, and `/send`, `/get` and `/play` do the same as the buttons. In the game, Left and Right pick a column, and Tab drops a piece.
- If Chat isn't open when someone writes, the taskbar says who it was, and a click on that opens it. RYGAN remembers the last 200 messages until it restarts.
- What you send isn't encrypted, so don't use it in a public network. Only computers in the same network can write to you, and nobody can put a file on your disk before you click.
- Your own programs can talk to other RYGANs, too. `programs/calls.h` says how, and `programs/chat.c` is an example.

## How RYGAN starts

RYGAN has its own bootloader, in `bootloader/`. When the VM starts, its BIOS only loads the first 512 bytes from the disk. They show which versions of RYGAN are there, and load the one that you pick, together with the rest of the bootloader. If nobody presses a key for 3 seconds, that's the newest one. The rest of the bootloader asks the BIOS how much memory there is, switches on the graphics and takes the processor from its 16-bit mode up to 32-bit and then 64-bit mode. In the end, it puts RYGAN in its place in the memory and starts it. The CD has 512 bytes of its own at its start, and otherwise the same bootloader. To the BIOS, that part of the CD looks like a floppy disk. That's an old trick with the name El Torito, and `build_cd()` in `compiler/build.c` shows how it works.

RYGAN itself is a folder with the file `start` (the bootloader, three programs and the kernel), the browser, the compiler and all of the code. When there's another CD in the drive than the last time, RYGAN copies that folder from the CD to its disk. `update` does the same with a CD that it has downloaded into the memory. The first 512 bytes of the disk only change after everything else is in its place. So if the power goes off in the middle of that, the version before still starts, and RYGAN tries again. `build` works the same way: what it makes goes into a folder like `rygan/5.0 (yours)`, and `start` comes last.

Newer PCs have UEFI in place of a BIOS. That can read files, so it finds a program by itself: `EFI/BOOT/BOOTX64.EFI`, on a tiny disk of its own (`bootloader/fat.S`) in the same ISO. The program is RYGAN's second bootloader, `bootloader/efi.c`. UEFI is already in 64-bit mode and has functions for the disks, the screen and the keyboard, so this one shows the same menu and then loads RYGAN from its disk, or all of the CD into the memory. That way, RYGAN doesn't need a driver for whatever it came from. On a USB stick, the first 512 bytes are `bootloader/stick.S`, with the list that says where the tiny disk is.

After that, RYGAN does without the oldest parts of a PC. Its clock ticks come from the processor itself (`kernel/uefi.c`), and keyboards and mice from `kernel/usb.c`, or from `kernel/ps2.c` in laptops.

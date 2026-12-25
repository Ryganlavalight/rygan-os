# RYGAN

Our own operating system, built from scratch in C. The full plan is in [RYGAN OS plan](https://claude.ai/artifact/6AiQooqmu3984DK7nTtYvL).

**Where we are:** milestone 6. RYGAN does several things at once: the clock and the counter at the top right keep going while you type. Even `busy`, a command that keeps the processor to itself for 5 seconds, doesn't stop them. Type `help` to see the other commands.

## Set up the PC (once)

1. Open PowerShell as administrator, run `wsl --install -d Ubuntu`, then restart the PC. If Ubuntu isn't in the Start menu afterwards, run the same command again.
2. Open **Ubuntu** from the Start menu and choose a username and password.
3. In Ubuntu, install the tools, sign in to GitHub and download the code:

   ```bash
   sudo apt update && sudo apt install -y git gh make gcc curl xorriso qemu-system-x86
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

`git pull` gets the newest version, `make` builds `rygan.iso` and `make run` boots it in a window. `explorer.exe .` opens the folder in Windows, so you can get at the ISO.

## Set up the test VM on Proxmox (once)

1. Open the **local** storage, then **ISO Images**, then **Upload**, and pick `rygan.iso`.
2. Click **Create VM** and change only these settings:

   | Tab | Setting |
   | --- | --- |
   | General | Name: `rygan` |
   | OS | ISO image: `rygan.iso`. Guest OS type: **Other** |
   | Disks | Delete the disk. RYGAN doesn't need one until milestone 7. |
   | CPU | 1 core |
   | Memory | 512 |
   | Network | Tick **No network device** |

3. Start the VM and open its **Console**.

After each new build, upload `rygan.iso` again (it replaces the old one), type `shutdown` in RYGAN and start the VM again. `reboot` isn't enough, because the VM only opens the new file properly when it starts. If RYGAN doesn't answer, use **Stop** in Proxmox, not **Shutdown**: RYGAN can't hear that button yet.

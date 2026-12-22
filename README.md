# RYGAN

Our own operating system, built from scratch in C. The full plan is in [RYGAN OS plan](https://claude.ai/artifact/6AiQooqmu3984DK7nTtYvL).

**Where we are:** milestone 1. The ISO boots to a menu that says RYGAN. The kernel comes in milestone 2, so pressing Enter shows an error for now.

## Set up the PC (once)

1. Open PowerShell as administrator, run `wsl --install`, then restart the PC.
2. Open **Ubuntu** from the Start menu and choose a username and password.
3. In Ubuntu, install the tools, sign in to GitHub and download the code:

   ```bash
   sudo apt update && sudo apt install -y git gh make curl xorriso qemu-system-x86
   gh auth login -h github.com -p https -w
   gh repo clone Ryganlavalight/rygan-os
   ```

   The sign-in asks one question (press Enter for yes), then shows a code to type in at https://github.com/login/device.

## Build it

```bash
cd ~/rygan-os
make
make run
explorer.exe .
```

`make` builds `rygan.iso` and `make run` boots it in a window. `explorer.exe .` opens the folder in Windows, so you can get at the ISO.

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

After each new build, upload `rygan.iso` again (it replaces the old one), then stop and start the VM.

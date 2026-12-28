##  SFW skin collection

Inspect with:

```
\script $player model julie_torn.tik
\script $player model julie_battle.tik
\script $player model julie_leather.tik
```
![Torn](./julie_torn.jpg) ![Battle](./julie_battle.jpg)  ![Leather](./julie_leather.jpg)

Costume cycler (add to autoexec.cfg):

```
set costume1 "script $player model julie.tik; set nextcostume vstr costume2"
set costume2 "script $player model julie_torn.tik; set nextcostume vstr costume3"
set costume3 "script $player model julie_battle.tik; set nextcostume vstr costume4"
set costume4 "script $player model julie_swamp.tik; set nextcostume vstr costume5"
set costume5 "script $player model julie_leather.tik; set nextcostume vstr costume1"
set nextcostume "vstr costume1"
bind k "vstr nextcostume"
```
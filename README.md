# CleanTube (3DS)

## 1. Serveur (PC / Raspberry Pi / VPS sur ton reseau)
    pip install -r server/requirements.txt     # + ffmpeg installe
    python3 server/server.py                    # ecoute sur le port 8080
Compte YouTube : ouvre http://IP:8080/admin, nom de profil + cookies.txt (export navigateur).
Sans cookies : tendances generiques. Likes/playlists : stockes sur le serveur, par profil.

## 2. Compiler le client
Installe devkitPro, puis :
    sudo dkp-pacman -S 3ds-dev 3ds-libjpeg-turbo
    cd cleantube && make          # produit cleantube.3dsx
Copie cleantube.3dsx dans sdmc:/3ds/ et lance via Homebrew Launcher.

## 3. .cia (optionnel)
Avec makerom + bannertool : fournis icon.png (48x48) et banner, genere .smdh avec smdhtool,
puis makerom -f cia -o cleantube.cia -elf cleantube.elf -rsf app.rsf -icon icon.icn -banner banner.bnr

## 4. Sur la 3DS
Fichier dsp1 requis pour le son : sdmc:/3ds/dspfirm.cdc (dump via DSP1).
Reglages : entre l'adresse du serveur (http://IP:8080) et le nom du profil.
Commandes lecture : A pause, gauche/droite ou L/R +-10s, haut/bas video precedente/suivante, Y like, B retour.

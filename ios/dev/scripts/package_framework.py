#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Package the local development iOS core as an XCFramework and its resources."""
import argparse
from pathlib import Path
import plistlib
import shutil
import subprocess
import zipfile

from project_paths import ROOT, MAST
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--output", type=Path, default=ROOT / "artifacts")
args = parser.parse_args()
OUT = args.output.resolve()
OUT.mkdir(parents=True, exist_ok=True)
framework = OUT / "MastRuntime.framework"
shutil.rmtree(framework, ignore_errors=True)
(framework / "Headers/include").mkdir(parents=True)
(framework / "Modules").mkdir()
for name in ("ios.h", "jit.h", "desktop.h", "layers.h"):
    shutil.copy2(MAST / "ios" / name, framework / "Headers" / name)
shutil.copy2(MAST / "ios/app/NativeServices.h", framework / "Headers/NativeServices.h")
shutil.copy2(MAST / "include/mbi.h", framework / "Headers/include/mbi.h")
shutil.copy2(MAST / "include/mast-types.h", framework / "Headers/include/mast-types.h")
shutil.copy2(MAST / "include/mast-addons.h", framework / "Headers/include/mast-addons.h")
graphics_header = (MAST / "ios/app/Graphics.h").read_text().replace('../../include/mbi.h', 'include/mbi.h')
(framework / "Headers/Graphics.h").write_text(graphics_header)
(framework / "Headers/MastRuntime.h").write_text('''#pragma once
#ifdef __cplusplus
extern "C" {
#endif
#include "ios.h"
#include "jit.h"
#include "desktop.h"
#include "layers.h"
#ifdef __cplusplus
}
#endif
#ifdef __OBJC__
#import "Graphics.h"
#import "NativeServices.h"
#endif
''')
(framework / "Modules/module.modulemap").write_text('''framework module MastRuntime {
  umbrella header "MastRuntime.h"
  export *
  module * { export * }
  link framework "CoreFoundation"
  link framework "Foundation"
  link framework "CoreGraphics"
  link framework "CoreText"
  link framework "ImageIO"
  link framework "Security"
  link framework "UIKit"
  link framework "Metal"
  link framework "MetalFX"
  link framework "QuartzCore"
  link framework "BackgroundTasks"
  link framework "AVKit"
  link framework "WebKit"
  link framework "UniformTypeIdentifiers"
  link "compression"
  link "resolv"
}
''')
(framework / "Info.plist").write_bytes(plistlib.dumps(dict(CFBundleIdentifier="fr.aniskedidi.mastruntime", CFBundleName="MastRuntime", CFBundleExecutable="MastRuntime", CFBundlePackageType="FMWK", CFBundleShortVersionString=plistlib.loads((MAST / "ios/app/Info.plist").read_bytes())["CFBundleShortVersionString"], CFBundleVersion=plistlib.loads((MAST / "ios/app/Info.plist").read_bytes())["CFBundleVersion"], MinimumOSVersion="17.4", CFBundleSupportedPlatforms=["iPhoneOS"])))
subprocess.run(["xcrun", "libtool", "-static", "-o", str(framework / "MastRuntime"), *[str(MAST / "build/ios" / n) for n in ("libmast.a", "runtime.a", "libreaders.a", "app/Graphics.o", "app/GraphicsPolicy.o", "app/NativeServices.o")]], check=True)
xcframework = OUT / "MastRuntime.xcframework"
shutil.rmtree(xcframework, ignore_errors=True)
subprocess.run(["xcodebuild", "-create-xcframework", "-framework", str(framework), "-output", str(xcframework)], check=True)
support = OUT / "MastRuntimeSupport"
shutil.rmtree(support, ignore_errors=True)
support.mkdir()
app = MAST / "build/ios/Payload/Mast.app"
for name in ("MastResources", "Frameworks", "licences"):
    shutil.copytree(app / name, support / name)
if (app / "MastFSR4").is_dir():
    shutil.copytree(app / "MastFSR4", support / "MastFSR4")
shutil.copy2(MAST / "LICENSE", support / "LICENSE")
shutil.copy2(MAST / "third_party_licensing.md", support / "third_party_licensing.md")
shutil.copy2(MAST / "build/ios/Mast.ipa", OUT / "Mast-iOS-development.ipa")
guide = OUT / "MastRuntime-README.md"
guide.write_text('''# MastRuntime iOS — essais locaux

Compilation de développement pour appareil iOS arm64 à partir d’iOS 17.4. Le cœur rapide de Mast sert aux essais locaux. Une distribution exige le cœur Rattle et le respect des licences.

1. Lier `MastRuntime.xcframework` à l’application.
2. Copier `MastRuntimeSupport/MastResources` dans ses ressources, sous le nom `MastResources`.
3. Si FSR4 est fourni, copier aussi `MastRuntimeSupport/MastFSR4` à la racine des ressources. Embarquer les bibliothèques de `MastRuntimeSupport/Frameworks` dans `Frameworks` et les signer avec l’application. Pour OpenCL, conserver le dossier `MetalCLCompiler.framework` à côté de `libmetalcl.dylib` et signer le framework lui aussi. Conserver les licences du dossier de support.
4. Définir la taille invitée avec `mast_ios_screen`. Exécuter `mast_ios_run` sur un thread de travail avec un conteneur accessible en écriture, le chemin de `MastResources` et celui du programme Windows complet. Appeler `mast_ios_run_in_folder` pour définir explicitement son lecteur D: avec un dossier parent validé.

Un hôte peut écrire un catalogue `folders.conf` au format Mast à côté du dossier indiqué par `MAST_CONTAINERS`. Configurer cette variable au démarrage de l’hôte. Interroger `mast_folder_container` pendant que le moteur est inactif, passer `mast_container_path` à `mast_ios_run`, puis libérer la référence avec `mast_container_free`. Le catalogue fournit le lecteur D:, le dossier de travail et les arguments propres à l’exécutable. L’hôte doit conserver le dossier du jeu dans l’espace de l’application.

Pour les redistribuables, appeler `mast_container_for` puis `mast_lacks` lorsque le moteur est inactif. L’hôte recueille le choix de la personne avant d’appeler `mast_lack_fetch` ou `mast_lack_install` sur un thread de travail. Libérer la liste avec `mast_lacks_free` et le conteneur avec `mast_container_free`. Ces références restent valides entre les lancements. `MAST_RESOURCES` peut désigner les ressources du framework au démarrage de l’hôte. Le chemin par défaut est `MastResources` dans le bundle principal.

5. Afficher les images obtenues par `mast_ios_frame` et relayer les entrées. Pour Direct3D, fournir les fonctions `MastLayerKind` de `layers.h`, puis présenter les couches Metal sur le thread principal.
   Pour exposer le microphone Windows, ajouter `NSMicrophoneUsageDescription` au plist de l’app hôte, demander l’autorisation iOS et appeler `mast_ios_microphone(1)` avant la session autorisée. Appeler `mast_ios_microphone(0)` après la fin de la session et de ses enfants. La capture est désactivée par défaut. L’hôte peut rétablir sa catégorie audio après la session.
6. Pour le traitement graphique natif, `Graphics.h` fournit les capacités MetalFX/HDR et la configuration par programme. Appeler `mast_graphics_update_screen` sur le thread principal avant le lancement, `mast_graphics_begin` avant `mast_ios_run`, utiliser `mast_graphics_display` pour le callback optionnel `MastLayerKind.display`, puis `mast_graphics_configure` après les propriétés et l’espace couleur du CAMetalLayer. La configuration est figée pour la session ; les valeurs HDR d’écran sont actualisées sur le thread principal. Appeler `mast_graphics_end` après la fin des queues GPU. Conserver les symboles hôtes pour les callbacks des ponts avec `-Wl,-export_dynamic`, comme dans l’application de référence, qui implémente cet ordre.
7. Activer `CADisableMinimumFrameDurationOnPhone` dans Info.plist. Calculer la plage `CADisplayLink.preferredFrameRateRange` avec `mast_graphics_refresh_policy(settings, mast_graphics_capabilities())` après la mise à jour de l’écran et à chaque changement de session/écran. `adaptiveRefresh` demande 30–maximum Hz sur écran ProMotion, ou 60–maximum avec génération d’images ; iOS choisit la cadence effective. Sans cette option, les modes 40/120 FPS et la génération demandent 120 Hz sur écran compatible. Publier avec `mast_graphics_note_display_rate` puis transmettre à `mast_ios_refreshed` la cadence du display link obtenue par `mast_graphics_link_rate(link.timestamp, link.targetTimestamp, maximum, fallback)`. Ce n’est ni une mesure de la dalle ni une garantie FreeSync/G-Sync. À 60 Hz, une durée minimale de 1/40 s peut être arrondie à 1/30 s. Recompiler l’hôte et toutes les copies du runtime après l’ajout du callback `MastLayerKind.display` ; cette structure de la préversion n’est pas une ABI binaire stable.

Les services natifs demandent `mast_native_services_install(controller, desktop)` une fois sur le thread principal et `mast_native_services_layout(left, top, scale)` à chaque changement du bureau. Lier WebKit et UniformTypeIdentifiers. Reconstruire ensemble le moteur et ses sept copies : le callback de livraison des événements a changé. Les tests natifs passent ; la validation avec des programmes Windows, les imprimantes physiques et les fichiers des fournisseurs externes reste à faire. Les notifications de fichiers échantillonnent les répertoires toutes les 200 ms. Le cache persistant est expérimental (`MAST_IOS_PERSISTENT_CACHE=1`), désactivé par défaut ; le framework fournit la détection, la sélection et l’installation explicite des redistribuables avec téléchargement vérifié. Les dialogues de la bibliothèque restent à intégrer.

Réglages graphiques : `upscaler` (`game`, `metalfx-spatial`, `metalfx-temporal` ou `fsr4-lite`), `frameGeneration` (booléen), `upscaleFactor` (1 à 2), `fpsLimit` (0/30/40/60/120), `textureLodBias` (-1 à 1), `drawableCount` (0/2/3), `hdr` (booléen). Les options d’upscaling/limite/textures passent par `MULLION_CONFIG` de Mullion ; elles concernent Direct3D 11/12. Le HDR est uniquement exposé sur un écran compatible et pour une demande explicite. Les luminances annoncées sont estimées depuis le headroom relatif iOS avec une référence de 100 nits, pas mesurées. FSR 4.1.2 INT8 Lite est natif via le module séparément licencié issu de WinMac et le pont de l’API publique AMD. Il demande iOS 26+, un GPU Apple9+ et les ressources embarquées. La génération MetalFX ×2 demande le chemin iOS 27+ ; elle insère une image entre deux images rendues à partir de la profondeur, des mouvements et des métadonnées du jeu. Les compteurs distinguent images rendues et interpolées réellement présentées. La limite de rendu est bornée à la moitié du rafraîchissement quand la génération est active. Les menus du jeu peuvent se déformer ; l’interpolation consomme du GPU et ne garantit aucun gain de FPS moteur. Les profils Control utilisent sa voie AMD et désactivent sa génération interne pour éviter un doublon. Le masque réactif optionnel FSR3 n’est pas consommé par le modèle porté. Les autres jeux doivent utiliser une API AMD ou NGX Direct3D 12 compatible et fournir ces données ; leur compatibilité n’est pas garantie. Le provider AMD de génération/swapchain n’est pas implémenté. Voir `reports/fsr4-framegen/README.md` dans les sources pour les preuves en partie.

Le mode `metalfx-temporal` choisit le moteur Apple avec les entrées AMD et DLSS/NGX compatibles. Le profil automatique Control utilise son entrée AMD. Les dispatches AMD, NGX/D3D11 et NGX/D3D12 sont comptés séparément dans `mast_graphics_snapshot()["temporal"]` ; ce sont des appels acceptés, distincts des images réellement affichées. Le modèle NVIDIA n’est pas exécuté ; le SDK public NVIDIA 310.9.16 vérifié ne fournit aucun runtime iOS. Les données AMD et NGX Direct3D 12 alimentent la génération automatique MetalFX ×2. Le suivi `frameGeneration.inputSource` distingue AMD (1) et NGX D3D12 (3). Une fonction NGX DLSSG active garde la main sur la génération pour éviter une seconde interpolation ; `externalGenerationActive` le signale et le HUD affiche alors la cadence globale. Le chemin automatique NGX D3D11 n’est pas raccordé. Les données NGX Super Resolution n’incluent pas nécessairement la caméra : ce chemin utilise les mouvements avec une caméra de repli. La compatibilité doit être vérifiée par jeu. Voir `reports/ngx-framegen22/README.md`.

Le suivi `frameGeneration` distingue les images présentées et les raisons de non-génération : `busySlotSkips`, `missingMetadataSkips`, `historyResets`, `heldQueueSkips` et `deferredQueueAttempts`. Les tentatives différées ne sont pas des images présentées. La file iOS peut enregistrer l’interpolation pendant une attente : soumission, présentation et signal restent ordonnés par la même file. Les six emplacements internes gardent leur protection par fence GPU ; ils sont distincts des deux ou trois tampons CAMetalLayer choisis dans l’interface. Les options `--framegen-slots` et `--framegen-held-queue` du lanceur de tests servent aux comparaisons explicites et ne sont pas des réglages utilisateur.

Contains code from WinMac by sahib453 and the WinMac contributors
https://github.com/sahib453/WinMac

L’adaptateur conserve sa licence GPL-3.0-or-later et les notices WinMac ; le runtime natif et les modèles AMD gardent leurs notices MIT, les adaptations Mast leur AGPL-3.0. Les licences sont incluses dans le dossier de support.

Les interfaces publiques sont `ios.h`, `jit.h`, `desktop.h`, `layers.h` et, pour les hôtes Objective-C/Swift, `Graphics.h`. L’application de référence est dans `upstream/mast/ios/app/` : hôte `main.m`, bibliothèque applications/jeux `Library.swift`, import `LibrarySupport.swift`/`ProgramImportView.swift`, catalogue des sept launchers et fiches adaptatives iPhone/Duo `LauncherViews.swift`, commandes bureau `DesktopControls.swift`, réglages/manettes `Frontend.*`, statistiques `Statistics.*`, chronométrage et historique de lancement `LaunchDiagnostics.*`, vignettes `Artwork.swift`/`ArtworkSupport.swift`, langues `Localization.swift` et `Localizations/`. Pour réutiliser cette interface, embarquer les dossiers `fr.lproj`, `es.lproj` et `en.lproj` à la racine des ressources de l’application.

Le profil Control propose aussi `reduceMotionEffects` (désactivé par défaut) dans Affichage : il coupe le flou de mouvement, la profondeur de champ, le grain et la distorsion au prochain lancement automatique. Les quatre valeurs précédentes sont sauvegardées séparément et restaurées au lancement suivant après désactivation de cette option. Les autres programmes ne reçoivent pas ces changements.

Les réglages par programme présentent quatre onglets visibles : Général, Affichage, Manettes et Commandes. Les cartes et lignes de la bibliothèque, ainsi que le menu en jeu, ouvrent directement Affichage. FSR 4 et MetalFX ont chacun une carte de sélection. Les presets `upscaleQuality` (`game`, `performance`, `balanced`, `quality`) utilisent respectivement le choix du programme, 50 %, environ 59 % et environ 67 % de résolution par dimension. Ils règlent `renderScale`/`upscaleFactor` et les requêtes de qualité de l’API AMD, sans changer le moteur ni la limite FPS. Le profil automatique Control applique aussi sa résolution interne ; les autres jeux peuvent demander un réglage dans leurs options. `fpsLimit = 0` est le défaut Sans limite, sous réserve de la borne de génération et des contraintes de présentation. `adaptiveRefresh = true` est le défaut ProMotion. Les anciens réglages restent lisibles et leurs plafonds explicites sont conservés. Les options du moteur s’appliquent au prochain lancement.

L’application de référence propose une mini-fenêtre dans Mast : `MiniPlayer.swift` et `MiniPlayer.h/.m` déplacent la vue de bureau existante dans un conteneur SwiftUI, sans seconde copie vidéo ni modification de la résolution Windows. L’hôte appelle ses méthodes sur le thread principal et conserve la suspension Metal lorsqu’une autre app passe au premier plan. Ce mode n’est pas un PiP système au-dessus des autres apps ; la capacité GPU d’arrière-plan est refusée pour l’équipe personnelle utilisée pour ces essais.

Le JIT exige encore l’assistance du débogueur du Mac à chaque nouvelle ouverture de l’application. Le helper Mac initialise une fois chaque page VM native reconnue par son marqueur, avec retour à l’ancienne méthode pour les hôtes antérieurs ; la taille réservée reste 128 Mio. Un lancement demandé en JIT est annulé si son activation échoue, sans bascule implicite en interprétation. Les cinq derniers journaux de processus et dix mesures JSON de lancement sont conservés dans le conteneur. Le mode interprété est disponible sans JIT, avec des performances réduites.

Validations antérieures sur le Duo : programmes Windows x86-64, fenêtre GDI en 720p, trois rendus Direct3D 12 successifs avec pixels GPU vérifiés ; trois tests de DirectDraw, Direct2D/WIC, DirectWrite (99 familles), GDI+ et services COM (lecture WMI, création d’objet TaskService sans enregistrer de tâche).

Control atteint une partie 3D et le déplacement, avec 27,0 FPS au clavier puis 44,67 FPS au stick tactile sur des passages différents (sortie 960 × 540, rendu 640 × 360, SDR sans ray tracing). Ces passages ne valident pas une longue session. Memory+ et la correction de remise à zéro des pages dépassent les anciens blocages Metal/V8. Les fichiers du jeu ne sont pas fournis.

Le build peut embarquer Vulkan, OpenGL/GLU avec WineMetalGL et Direct3D 3–9 avec DXVK/D7VK en option de profil. La disponibilité dépend des bibliothèques et des fichiers de configuration présents dans MastRuntimeSupport. OpenCL exige le compilateur MetalCL iOS correspondant. D3DMetal exige un framework Apple compilé pour iOS. Schannel demande le cœur construit avec GnuTLS et ses bibliothèques dans Frameworks. DirectDraw et GDI+ rendent une copie réutilisable après un arrêt propre. Une copie qui conserve des objets est retirée. Direct2D/DirectWrite/WIC et les services COM disposent de quatre copies chacun et les retirent après usage. Une fois les copies épuisées, rouvrir Mast et réactiver le JIT. Le bouton Touches masque/réaffiche les commandes à chaud ; le mode Manette les garde masquées et le mode Automatique les masque à la connexion d’une manette physique. Triangle et R1 sont espacés avec placement adaptatif. Les statistiques se masquent à chaud ; l’occupation GPU indique n/d pour les soumissions Metal 4 sans mesure complète. Voir reports/library-audit dans les sources pour le détail et les preuves.
''')
archive = OUT / "MastRuntime-iOS-development.zip"
with zipfile.ZipFile(archive, "w", compression=zipfile.ZIP_DEFLATED) as package:
    for item in (xcframework, support, guide):
        for file in sorted(item.rglob("*")) if item.is_dir() else (item,):
            if file.is_file():
                package.write(file, file.relative_to(OUT))
print("Local development framework:", xcframework)
print("Local development archive:", archive)

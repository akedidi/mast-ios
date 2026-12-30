# Mast iOS — bêta développeur 0.1.0

Port communautaire de [Mast](https://github.com/metalsharp/mast) pour **iPhone**, avec une interface adaptée aux écrans compacts et au Duo. Mast exécute localement des applications et jeux Windows x86-64 sur Apple silicon. Ce fork s’appuie sur le port iOS expérimental déjà présent dans Mast ; le moteur Windows et le traducteur ne sont pas une création de ce fork.

**Version source : `0.1.0-ios-beta.1` · Base officielle : Mast `v1.0.40` · État local documenté : build 23, 30 décembre 2026.** Cette première bêta est destinée aux développeurs. La stabilité et la compatibilité restent en cours de validation. **Aucune release GitHub ni application binaire téléchargeable n’est publiée à ce stade.** Une release sera préparée après stabilisation.

## Aperçu sur appareil réel

### Control Resonant, avec statistiques

![Control Resonant sur le Duo : 32 FPS rendus et 64 FPS affichés](assets/ios/control-build23-fps.png)

Capture réelle du **build 23**, au point de reprise : le HUD indique **32 FPS rendus / 64 FPS affichés**, avec MetalFX Temporal, entrée AMD et génération d’images ×2. C’est un relevé instantané : il ne constitue pas une moyenne ni une garantie de 64 FPS en déplacement. Les comparaisons contrôlées de déplacement du build 23 restent à terminer.

### Écran d’accueil de Mast iOS

![Bibliothèque Mast iOS sur le Duo](assets/ios/mast-home-build21.png)

Bibliothèque installée sur le Duo, capture du build 21 : recherche, catégories, vignette du jeu, lancement, raccourci Affichage et état du JIT. Les captures sont issues des essais réels ; les visuels des jeux appartiennent à leurs ayants droit.

## Ce qui change par rapport à Mast d’origine

La comparaison porte sur la base officielle **v1.0.40**, commit `3d1493946f2eecf4167a71d2be81dfec0a57c155`, et son port iOS expérimental. Ce tableau décrit les adaptations de ce fork, pas une réécriture des moteurs amont.

| Domaine | Base Mast officielle | Adaptations de ce fork |
| --- | --- | --- |
| Plateforme | Projet principalement macOS, avec base iOS expérimentale | Hôte iOS arm64, compilation des ponts, signature de développement et outillage de validation |
| Bibliothèque | Interfaces et infrastructure du projet amont | Bibliothèque SwiftUI applications/jeux/installateurs, import de dossiers ou `.exe`, favoris, recherche et profils par programme |
| Présentation | Base iOS amont | Interface adaptative portrait/paysage, écrans compacts/Duo, texte agrandi, français/espagnol/anglais, vignettes Steam ou icônes Windows |
| Commandes | Infrastructure d’entrée Mast | Sticks et boutons tactiles réglables, masquage immédiat, mode manette, clavier/pavé tactile et gestes bureau |
| Session | Hôte expérimental | Menu en jeu, statistiques RAM/Metal/thermique, FPS rendus et affichés séparés, mini-fenêtre à l’intérieur de Mast |
| Mémoire | Réservations et allocateurs amont | Marge d’adresses pour les bibliothèques natives, arènes Direct3D limitées à 256 Mio chacune sur iOS, correction de remise à zéro des pages, prise en compte de Memory+ |
| Graphismes | Mullion et ses API Windows/Metal | Adaptation iOS et cycle de vie GPU, réglages MetalFX/FSR4, génération MetalFX ×2, télémétrie temporelle, profil Control |
| Développement | Outils et tests Mast | Scripts iOS, programmes Windows de validation, contrôles de l’interface, des traductions et des bibliothèques |

Le build 23 réduit aussi le travail de dessin du retour visuel des sticks et ajoute une option par jeu pour réduire flou de mouvement, profondeur de champ, grain et distorsion. **Aucun gain de FPS n’est encore attribué à ces changements.**

## Performances observées et limites

Sur le **Duo physique**, une séquence historique de deux minutes du **build 21**, au même point de reprise avec alternance point fixe/rotation de caméra, donne **30,2–32,0 images réelles/s** et **60,5–64,0 images affichées/s**. Conditions : sortie **800 × 450**, entrée temporelle **400 × 225**, MetalFX Performance, génération ×2, trois tampons, détails Handheld, SDR, sans ray tracing, téléphone chaud. Il s’agit des plages des moyennes de six fenêtres de vingt secondes, pas des minima instantanés.

![Control, relevé historique build 21 : 30 FPS rendus et 60 FPS affichés](assets/ios/control-build21-fps.png)

Ces résultats ne prouvent ni 60 FPS sans interpolation, ni la fluidité de toutes les scènes, ni une longue session stable. Les performances en déplacement peuvent être inférieures ; leur validation demeure ouverte. La chaleur, les shaders déjà compilés et la scène influencent fortement les relevés. [Protocole, mesures sélectionnées et limites](ios/dev/VALIDATION.md).

## Graphismes : ce qui est réellement intégré

- **MetalFX** spatial/temporel et **FSR 4.1.2 INT8 Lite**, avec préréglages Performance/Équilibré/Qualité et options par programme.
- **Génération d’images Apple MetalFX ×2** ; les compteurs distinguent images rendues et images affichées. Elle ne double pas la vitesse du moteur de jeu ni la réactivité des commandes.
- Compatibilité publique **DLSS/NGX → MetalFX ou FSR4** : le modèle NVIDIA et sa Multi Frame Generation ne s’exécutent pas sur iOS. Le test D3D12/NGX dédié du build 22 reçoit 150 reconstructions et présente 144 images interpolées ; dans Control, le choix DLSS ne produit toujours aucun dispatch NGX de reconstruction accepté. Le profil automatique utilise l’entrée AMD.
- FSR4 exige **iOS 26+**, un GPU **Apple9+** et des modèles/shaders préparés séparément ; la génération utilise la voie **iOS 27+**. Un jeu doit fournir couleur, profondeur, vecteurs de mouvement et jitter par une voie temporelle compatible. Ce n’est pas une activation universelle pour tous les jeux.

## Mémoire : inspiration Madeira iOS

Merci au projet [**Madeira**](https://github.com/willfaust/Madeira), dont la documentation publique sur **Memory+** et les grandes réservations d’adresses a orienté le diagnostic. Elle a aidé à distinguer le budget de RAM autorisé, l’espace d’adresses virtuelles et les réservations de Chromium/V8.

Dans nos essais, l’autorisation Apple `com.apple.developer.kernel.increased-memory-limit`, effectivement accordée par Xcode et vérifiée dans la signature, a fait passer le budget disponible à l’ouverture d’environ **3,5 à 8,58 Go** et permis une zone Windows de **32 Gio d’adresses virtuelles**. Cela ne signifie pas que 32 Gio de RAM sont disponibles. L’autorisation d’adressage étendu est distincte et n’a pas été nécessaire à cette progression.

**Aucun correctif du cœur Wine de Madeira n’a été repris dans le cœur Mast.** Les adaptations de réservation et de mémoire Mast sont propres à ce port. Les résultats dépendent de l’appareil et du profil de signature ; Memory+ seul ne résout pas toutes les demandes V8. Voir le [guide Memory+ Madeira](https://github.com/willfaust/Madeira/blob/bbe835dea74c158cd93e5fa5f418316b9aedee0a/docs/guides/17-memory-plus.md) et les [crédits détaillés](ios/dev/CREDITS.md).

## Compiler et essayer

```sh
git clone --branch ios --recurse-submodules https://github.com/akedidi/mast-ios.git
cd mast-ios/ios/dev
```

Le [guide développeur](ios/dev/README.md) décrit les dépendances épinglées, la compilation, la préparation des ressources graphiques, la signature avec votre compte et les tests. Les sources additionnelles sont dans `ios/app/` et `ios/dev/`, les adaptations de Mullion dans un patch séparé. [Versions des sources](ios/dev/sources.json) · [Notes de bêta](ios/dev/CHANGELOG.md).

Xcode et un appareil iOS arm64 sont nécessaires. Cible minimale de l’hôte : iOS 17.4 ; essais physiques documentés sous iOS 27.3. Les fonctions graphiques avancées ont des exigences plus élevées. Le JIT nécessite l’assistance du débogueur selon le protocole Mast après chaque fermeture complète. Aucun fichier de jeu, certificat Apple, profil de signature ni IPA signé n’est inclus. Utilisez votre propre copie des programmes.

Le cœur rapide Rust est réservé aux essais locaux selon les règles Mast. Une distribution binaire nécessitera le cœur Rattle, ses validations et le respect des licences. La construction complète de cette nouvelle copie de publication depuis zéro n’a pas encore été exécutée ; les résultats sur appareil proviennent de l’espace de développement local.

## Limites de la bêta et suite

Neuf des quatorze ponts recensés dans l’audit macOS sont embarqués dans le build iOS audité ; cela ne garantit pas leur couverture API complète. OpenGL/GLU, Vulkan, OpenCL et Direct3D 3–8 restent absents du paquet iOS. Les runtimes Mono et les DLL Windows SDL2/SDL3 du paquet macOS ne sont pas embarqués. La mini-fenêtre reste dans Mast ; elle ne continue pas au-dessus d’autres apps.

Restent notamment à stabiliser : déplacements et longues sessions dans Control, récupération mémoire et relances répétées, manette physique/vibrations/son audible, compatibilité des applications et déploiement sur d’autres iPhone. Les nouveaux ponts DirectDraw/drawing/GDI+/services disposent d’un nombre limité de copies de chargement ; il peut être nécessaire de rouvrir Mast et de réactiver le JIT après quatre utilisations d’un même pont. Aucun nouvel essai sur iPhone 14 n’est revendiqué.

Les retours doivent préciser appareil/iOS, réglages, programme, étapes de reproduction et si les FPS sont rendus ou interpolés. Retirez les données personnelles des journaux avant de les partager. **La release sera créée une fois les développements stabilisés.**

## Crédits et licences

- **Mast / metalsharp et ses contributeurs** : moteur, traduction x86-64 → arm64, API Windows, port iOS expérimental et identité visuelle. [README officiel conservé](README.upstream.md), [licence](LICENSE), [provenance](PROVENANCE.md) et [règles clean-room](CLEANROOM.md).
- **Mullion et ses contributeurs** : moteur graphique Direct3D/Metal, conservé séparément sous sa licence ; patch iOS fourni.
- **Madeira / willfaust et ses contributeurs** : inspiration documentaire pour Memory+ et le diagnostic des réservations mémoire, sans reprise du cœur Wine.
- **AMD FidelityFX**, **Apple MetalFX**, LLVM, FFmpeg, dav1d et les autres dépendances conservent leurs droits et notices.

Contains code from WinMac by sahib453 and the WinMac contributors  
https://github.com/sahib453/WinMac

Le matériel WinMac adapté pour la préparation FSR4 garde ses notices GPL-3.0-or-later et ses crédits dans `ios/dev/ports/winmac/`. Il a été modifié pour iOS. Les autres composants gardent leurs licences propres ; aucun changement de licence global n’est revendiqué. [Crédits et versions](ios/dev/CREDITS.md) · [Licences tierces Mast](third_party_licensing.md).

Ce fork communautaire n’est pas une version officielle de Mast et n’est pas affilié aux éditeurs des jeux ou aux projets cités.

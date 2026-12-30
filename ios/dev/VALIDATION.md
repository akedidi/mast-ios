# Validation de la bêta source

## Build 41

Les cinq fonctions `mast_lacks`, `mast_lacks_free`, `mast_lacks_answer`,
`mast_lack_fetch` et `mast_lack_install` utilisent la logique Mast partagée.
Sur simulateur, un programme Windows x64 demande OpenAL. Son installateur
de test échoue avec le code 5, réussit à la tentative suivante avec le code
3010 et laisse une DLL que le programme charge. La relance de l’installation
détecte la DLL existante. Un autre conteneur conserve sa dépendance manquante.

Le test de téléchargement accepte un installateur VC14 x64 signé par
Microsoft, refuse un exécutable non signé et annule un transfert. Les fichiers
temporaires sont supprimés avec leur résultat. L’installateur Microsoft est
téléchargé et vérifié dans ce test. Son exécution reste à valider.

Le framework rend `MAST_CONTAINER_IN_USE` lorsqu’une analyse entre en
concurrence avec un invité. Il reprend ses analyses après la sortie et
conserve les références de conteneur entre les lancements. Le code Windows
`0xc0000135` et le code d’installation `3010` reviennent en entier à l’hôte.

La parité complète reste ouverte, dont Windows 32 bits et ARM64/ARM64EC,
D3DMetal, l’intégration des dialogues d’installation à la bibliothèque et
la validation du cœur Rattle correspondant aux dernières sources.

## Build 40

Le build de développement arm64 compile pour iPhone. L’intégrité de l’IPA et
de l’archive XCFramework, l’import Swift et la liaison Objective-C ont été
vérifiés. Le build emploie le cœur Rust de développement. Les essais du build
40 ont été menés sur simulateur iOS.

- Sept phases de régression exécutent des programmes Windows x64 avec leurs
  imports d’origine. Elles couvrent les notifications de fichiers, le PDF,
  l’accessibilité, le sélecteur, WebKit, les sockets et le dossier partagé
  dans un lancement parent-enfant. [Résultats](evidence/build40-services.json)
- Le catalogue `folders.conf` fournit le même conteneur à deux exécutables.
  Le programme Windows vérifie le lecteur D:, le dossier de travail et
  l’ordre des arguments. Le dossier le plus profond a priorité et un dossier
  explicitement fourni au lancement remplace les réglages du catalogue.
- GDI+ passe 100 relances avec une seule copie du pont. Un bitmap laissé actif
  entraîne le retrait de sa copie. Les deux relances suivantes réussissent.
- L’audit compte 13 passerelles embarquées sur 14. Les cinq fonctions
  publiques de détection et d’installation des redistribuables restent à
  porter. [État du portage](../PORTING.md)

## Origine des résultats

Les résultats physiques ci-dessous proviennent de l’espace de développement local. Ils ne constituent pas une reconstruction de cette copie de publication à partir d’un clone vierge. Les scripts publiés ont été adaptés aux chemins du dépôt et à la sélection explicite de votre appareil ; la signature utilise votre propre compte.

## Control et FPS

- Build 23 : capture réelle au point de reprise, HUD 32 FPS rendus / 64 FPS affichés. Mesure instantanée ; benchmarks contrôlés en déplacement encore incomplets. Aucun gain attribué aux nouvelles optimisations tactiles.
- Build 21 : six fenêtres de vingt secondes, alternance point fixe/rotation, MetalFX Performance, entrée 400 × 225, sortie 800 × 450, génération ×2, trois tampons, Handheld, SDR, sans ray tracing, téléphone chaud. Plage des moyennes : 30,2–32,0 images réelles/s ; 60,5–64,0 affichées/s. Zéro échec de génération sur ces fenêtres. Voir [données sélectionnées](evidence/build21-sustain.json).
- Des passages en déplacement plus anciens ont donné 27,0 puis 44,67 FPS sur des scènes différentes : ils ne prouvent aucun gain causal et ne sont pas directement comparables aux chiffres interpolés ci-dessus.
- Build 22 : test synthétique D3D12/NGX, 150 reconstructions / 144 images interpolées, aucun échec. Ce n’est pas un résultat DLSS dans Control. Le profil automatique Control utilise l’entrée AMD.

Les compteurs utilisent les présentations des drawables Metal. Le compteur de rafraîchissement de l’interface n’est pas un benchmark de jeu. Les FPS interpolés ne mesurent pas la latence des commandes. Les données sélectionnées ne contiennent pas d’identifiant d’appareil, de compte Apple ou de chemin personnel.

## Vérifications historiques dans l’espace de travail

Build 23 : compilation/signature Memory+ et installation sur le Duo ; 373 clés par langue, 72 rendus d’interface et 100 cycles de contacts simultanés selon le rapport local. Aucun benchmark validé du gain en déplacement. La suite iOS sur appareil a auparavant vérifié exécution Windows/JIT, GDI, pixels D3D12, import/texte Windows et des ponts supplémentaires ; ces essais ne valident pas toutes les fonctions ni toutes les applications.

Memory+ : environ 8,58 Go disponibles à l’ouverture et zone virtuelle Windows de 32 Gio ; les deux valeurs ne mesurent pas la même chose. Réservation V8 et défaut de remise à zéro des pages dépassés dans les essais. Aucun correctif Wine Madeira repris dans Mast.

## Limites ouvertes

Longues sessions, fluidité en déplacement, récupération mémoire et nombreuses relances, manette physique/vibrations et son audible, autres appareils, parité macOS complète, fonctionnalités GPU avancées selon iOS/GPU. La capture d’accueil date du build 21, celle du HUD principal du build 23. Aucun nouvel essai iPhone 14.

## Vérifications de publication

Les résultats de vérification de la copie de publication sont consignés dans le rapport local de publication. Aucune nouvelle installation ni exécution du jeu n’est nécessaire pour documenter les captures historiques.

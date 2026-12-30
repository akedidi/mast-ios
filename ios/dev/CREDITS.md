# Crédits du port iOS

Mast : https://github.com/metalsharp/mast, v1.0.40 (`3d1493946f2eecf4167a71d2be81dfec0a57c155`). Le fork étend le port iOS expérimental de Mast ; il ne revendique pas la création du moteur.

Mullion : https://github.com/aaf2tbz/mullion, base `2660f26dfdf77085a85e7057f5d3777f69bf9704`. Les modifications locales sont livrées sous forme de patch, avec la licence d’origine dans `patches/Mullion-LICENSE.txt`.

Madeira : https://github.com/willfaust/Madeira, documentation consultée au commit `bbe835dea74c158cd93e5fa5f418316b9aedee0a`. Inspiration pour Memory+, la distinction RAM/adresses virtuelles et le diagnostic V8. Aucun correctif du cœur Wine n’a été repris dans Mast. Sources :

- [Guide Memory+](https://github.com/willfaust/Madeira/blob/bbe835dea74c158cd93e5fa5f418316b9aedee0a/docs/guides/17-memory-plus.md).
- [Documentation de la bibliothèque](https://github.com/willfaust/Madeira/blob/bbe835dea74c158cd93e5fa5f418316b9aedee0a/docs/LIBRARY.md).
- [Réservations alignées](https://github.com/willfaust/Madeira/commit/c1dfe53f4c4792091bc2f76286ca639560dd33c1).

Contains code from WinMac by sahib453 and the WinMac contributors  
https://github.com/sahib453/WinMac

WinMac, commit `1cff14ca14533bc285e911e0a8a3c1ee39a682ee` : préparation FSR4 modifiée pour iOS ; [notice](ports/winmac/NOTICE), [licence](ports/winmac/LICENSE), [port](ports/winmac/PORT.md). Les modèles et runtimes FSR4 ont leurs propres notices et ne sont pas redistribués dans cette bêta source.

AMD FidelityFX : types publics API sous MIT, notice dans `ports/amd-fidelityfx/LICENSE`. Apple MetalFX et les SDK Apple gardent leurs conditions. LLVM, FFmpeg, dav1d et les dépendances amont gardent leurs licences. Voir également [les licences Mast](../../third_party_licensing.md).

Les captures montrent l’application locale et un jeu appartenant à ses ayants droit. Aucun exécutable, donnée de jeu ou sauvegarde n’est fourni.

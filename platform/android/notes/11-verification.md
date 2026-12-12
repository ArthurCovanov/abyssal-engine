# 11 — Statut de vérification (2026-11-25)

**Émulateur** `Medium_Phone_API_36.1` (Android 16, x86_64, gfxstream Vulkan sur le GPU NVIDIA de l'hôte) :

- install + start OK
- moteur créé
- première frame rendue
- ~600 frames/s
- triangle visible et rotatif (captures d'écran)
- Entrée change la couleur de fond et Espace met la rotation en pause (chemin d'entrée clavier)
- Home → `SURFACE_DESTROYED`, relance → `SURFACE_CREATED` et rendu de nouveau
- rotation → `SURFACE_RESIZED` 2400x1080 et retour, pas de crash
- Back → quit → moteur détruit

Aucune erreur `VUID`/`VK_ERROR` dans logcat (couches de validation non packagées, `settings.debug = 0`).

**Non exécuté** sur un appareil ARM physique.

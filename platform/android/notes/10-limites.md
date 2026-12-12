# 10 — Limites connues (v0)

- **Paysage déformé** (pas de pré-rotation du swapchain) : après une rotation, le moteur recrée le swapchain depuis `currentExtent`/`currentTransform`, mais l'image reste dans la taille native (portrait) du panneau et est étirée vers la fenêtre paysage (émulateur SurfaceFlinger : bounds de calque 1080x2400, scale d'affichage 2.22 x 0.45). Un correctif correct nécessite que le renderer gère `currentTransform` (étendue de swap + rotation de l'espace de clip), c'est-à-dire un changement de contrat moteur/shader.
- Le triangle de démo est dimensionné pour des fenêtres paysage : en portrait, ses vertices dépassent les bords gauche/droit (aspect = width/height < 1).
- Axes gamepad, défilement et multi-touch ne sont pas mappés.
- Les diagnostics du renderer utilisent `printf` : visibles dans logcat uniquement en builds Debug (`android_stdio.c`).
- Le mode de présentation est choisi par le moteur ; sur l'émulateur le taux de frame n'est pas limité par le vsync.
- Non testé sur un appareil ARM physique.
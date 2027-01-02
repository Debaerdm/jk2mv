# JK2MV : feuille de route « remaster »

> Établie le 2026-10-04 à partir d'une lecture du code (aucune mesure n'a pu être faite : pas de GPU ni d'assets dans l'environnement d'analyse). Les identifiants (`VQ-4`, `FE-2`, …) renvoient à [roadmap-opportunities.md](roadmap-opportunities.md), qui détaille chaque piste avec ses références `fichier:ligne`.

## 1. En bref

L'objectif : que JK2MV devienne le build de JK2 qui **impressionne dès la première capture d'écran**, et qui **tient un 32 joueurs au sabre** sans casser un seul serveur, client ou mod 1.02/1.03/1.04. Chaque nouvel effet est financé par un gain de perf trouvé dans le même bout de code, et tout reste opt-in : l'apparence classique reste le défaut.

Les trois gains phares :
1. **`preset enhanced`** : une commande, ou un choix dans Setup > Vidéo, active anisotrope 16x, MSAA 4x, anticrénelage du feuillage, glow adapté à la résolution de l'écran et étalonnage couleur avec écran partagé avant/après. Le tout aussi rapide qu'aujourd'hui, et plus rapide avec le glow allumé.
2. **Director's cut** : n'importe quelle démo de 2003 rejouée avec caméra libre, trajectoires de caméra, ralenti et export MP4 en une commande, sous tous les mods.
3. **Lumière nouvelle génération sans perte de fps** : bloom HDR, lumière de sabre calculée par pixel, supersampling. Ensuite, travail CPU (Ghoul2, VBO) et serveur pour que les grosses bastons restent fluides.

*Comment j'ai arbitré entre les trois brouillons.* Le brouillon « wow d'abord » donne la meilleure structure : il montre quelque chose dès la semaine 2-3, sans nouvelle infrastructure GL. J'y ai greffé la phase 0 du brouillon « sûr », qui pose CI, baseline et images de référence avant tout code. Du brouillon « perf d'abord », j'ai gardé les seuils go/no-go mesurés et la règle « pas de chiffres, pas de merge ». J'ai écarté le serveur en phase 7 du brouillon « sûr » : trop loin pour l'objectif « plus de charge ».

## 2. Où on part

- **Renderer GL 1.x en pipeline fixe.** Tout passe par le buffer CPU `tess` (tr_local.h:1513), plafonné à 1000 sommets (qfiles.h:10), puis par `glDrawElements` sur tableaux clients (tr_shade.cpp:151-187). Il n'y a ni VBO, ni FBO, ni GLSL. Seuls le glow et le gamma post-process utilisent des programmes ARB.
- **Ce qui existe déjà, à ne pas réinventer :**
  - LUT 3D 64³ appliquée à chaque frame par le gamma post-process (`r_gammamethod 2` par défaut : sdl_window.cpp:1019, tr_image.cpp:2975-2995, tr_backend.cpp:1305-1357) ;
  - `r_DynamicGlow` et ses 6 réglages (tr_init.cpp:1075-1081), `.dynGlow`, `r_saberGlow` ;
  - `r_ext_multisample`, anisotrope (défaut 2), `r_highdpi`, `r_mode -2` ;
  - `.menu_patch` depuis assetsmv.pk3, qui est exempté de sv_pure (files.cpp:347-349, 1336-1341) ;
  - `timedemo`, `activeAction`, `com_speeds`, `r_speeds` 1-7, `cl_autoDemo`, `video` (AVI MJPEG).
- **Le preset retail « High Quality » met déjà `picmip 0` et le trilinéaire** (mvsdk ui_main.c:4316-4341). La valeur ajoutée d'un preset tient donc à l'anisotrope, au MSAA, à l'alpha-to-coverage, au glow, au LOD et à l'étalonnage. Il ne faut pas vendre « textures pleine résolution » comme une nouveauté.
- **Bugs et goulots vérifiés dans le code :**
  - `qglFinish()` inconditionnel à chaque frame dès que le glow est actif (tr_backend.cpp:1059).
  - Le glow tourne aussi dans les vues miroir et portail : la condition à tr_backend.cpp:1040 ne teste pas `isPortal`.
  - Le gamma post-process re-spécifie sa texture à chaque frame avec `qglCopyTexImage2D` (tr_backend.cpp:1326). Pire, `sceneImage` est allouée en `GL_RGBA16` flottant (tr_image.cpp:2816-2823), puis ré-allouée en RGBA à chaque frame.
  - `glFinish` à chaque swap sur les frames sans vue 3D, donc dans les menus (tr_backend.cpp:1268).
  - Avec exactement 32 dlights, `1U<<32` éteint toute la lumière dynamique du monde. La branche `>` ne peut jamais s'exécuter (tr_world.cpp:752-757), car `RE_AddLightToScene` plafonne à 32 (tr_scene.cpp:291).
  - `cl_avi.cpp:433` teste `s_backend`, une cvar qui n'existe pas dans jk2mv (le moteur utilise `s_UseOpenAL`).
  - `sv_fps` n'a aucune borne haute : au-delà de 1000, `frameMsec` vaut 0 et la boucle à sv_main_frame.h:79/150 ne se termine jamais.
- **Mesure et CI quasi inexistantes.**
  - Timers à la milliseconde, et `timedemo` plafonné à 1000 fps (common.cpp:2904).
  - `tests.yml:46` compile avec `-DBuildMVMP=OFF -DBuildMVDED=OFF`, donc aucun test n'exécute le moteur.
  - `build.yml:179` (`windows-2019`) et `build.yml:263` (`macos-12`) visent des runners GitHub retirés.
- **Limites dures, non négociables :** 32 clients, 1024 entités, 256 entités par snapshot côté cgame, `MAX_MSGLEN`, `PACKET_BACKUP`, et mvapi.h, qu'un fork n'a pas le droit de modifier (mvapi.h:18-22).

## 3. Feuille de route

Légende de compatibilité : **T** = transparent (image et protocole identiques) · **O** = opt-in client, classique par défaut · **S** = serveur seul, transparent pour les clients.

### Phase 0 : un socle mesurable (2-3 week-ends)
**Objectif.** Figer l'apparence classique et les chiffres actuels avant de toucher quoi que ce soit, remettre la CI au vert, et livrer les correctifs gratuits.
**Ce que les joueurs verront.** Dans un FFA chargé, la lumière des sabres sur les murs ne clignote plus. Les vidéos enregistrées sous OpenAL ne sortent plus avec une piste audio cassée.

| id | titre | effort | compat |
|---|---|---|---|
| BM-17 | runners CI : windows-2022, macos-13/14 (garder ou abandonner le build XP est ta décision) | S | T |
| BM-3 | baseline client sans code : 3 démos × 3 presets × 5 runs + PresentMon | S | – |
| BM-4 | images de référence (golden frames) de l'apparence classique : `activeAction` + `screenshot_tga` sous timedemo | S | – |
| BM-1 | `Sys_Microseconds` (QPC / `CLOCK_MONOTONIC`) dans `com_speeds`, `SV_Frame` et les timers du renderer | S | T |
| FE-2 | correctif des 32 dlights (`>=`, masque complet `0xFFFFFFFF`) : commit isolé, à proposer en amont | S | T |
| PX-11 | `cl_avi.cpp:433` → tester `s_UseOpenAL` et supprimer la piste audio avec un avertissement | S | T |
| SV-14a | borner `sv_fps` à 1000 | S | S |
| BM-18/VQ-18 | CVARS.rst : `sv_hibernateTime` fantôme, `sv_hibernateFps` vaut 4 et non 5, `con_timestamps`/`r_printMissingModels` valent 0, `r_dynamicGlow 2` et ses réglages | S | T |

**Avancement.**
- **Livré :** BM-17 (runners CI windows-2022 et macOS récents, job WinXP de nouveau bloquant), BM-1 (`Sys_Microseconds` dans `com_speeds`, `SV_Frame` et les timers du renderer), FE-2 (32 dlights), PX-11 (piste audio des AVI sous OpenAL), SV-14a (`sv_fps` borné à 1000) et BM-18/VQ-18 (CVARS.rst). S'y ajoutent les tests : 778 tests unitaires sous ctest au 2026-10-05, et les tests de fumée Linux de la phase 2 (BM-11/12).
- **Outil prêt pour BM-3 :** `tools/bench/jk2bench.ps1` lance les runs (presets de mesure cpu, classic, gpu) et écrit un CSV ; il accepte les chemins absolus, `.\home\` et les listes de presets.
- **Reste, à faire sur ta machine (§6) :** BM-3 (baseline) et BM-4 (images de référence). Sans elles, les critères chiffrés des phases 1 à 4 restent ouverts.

**Critère de fin.** Un fichier `docs/benchmarks/baseline.md` contient, pour chaque couple (démo, preset) : médiane des fps, p99 du temps de frame, écart entre runs inférieur à 3 %, SHA-256 de chaque démo, GPU et pilote. 10 à 20 TGA de référence par démo sont archivées. `com_speeds 1` sur jk2mvded avec 8 bots n'affiche plus `all:0`. Tous les jobs CI démarrent et passent.

### Phase 1 : le remaster en une commande (6-8 semaines, environ 10 petites PR)
**Objectif.** Le premier « wow », construit uniquement sur ce qui existe déjà (LUT, glow, MSAA, menu_patch). Chaque effet est payé par un correctif de perf dans le même chemin de code.
**Ce que les joueurs verront.** `preset enhanced` donne un anisotrope 16x, un MSAA 4x avec herbe et rambardes anticrénelées, et des halos de sabre lisses en 1440p et 4K au lieu d'un 320×240 agrandi. Des ambiances couleur optionnelles (`cinematic`, `vivid`, `cold`, `warm`, `noir`) s'accompagnent d'un écran partagé avant/après. Un overlay non-cheat affiche les fps, le 1 % low et la courbe des temps de frame, pour prouver que tout ça ne coûte rien. `preset classic` restaure exactement l'apparence d'origine.

| id | titre | effort | compat |
|---|---|---|---|
| RB-2a | supprimer le `qglFinish` du glow (tr_backend.cpp:1059), avec `r_dynamicGlowFinish 1` comme porte de secours | S | T |
| VQ-4 | `sceneImage` allouée en `GL_RGBA8` et `qglCopyTexSubImage2D` à la place de `CopyTexImage` (tr_backend.cpp:1326) | S | T |
| RB-11b | pas de `glFinish` au swap sur les frames de menu (tr_backend.cpp:1268) | S | T |
| VQ-3 | `r_DynamicGlowWidth/Height 0` = taille auto (environ écran/4, rayon constant à l'écran) ; glow sauté si `viewParms.isPortal` | S | O |
| VQ-2 | `r_colorGrade`, `r_saturation`, `r_contrast`, `r_vibrance`, `r_colorLUT <image>` intégrés à la LUT 64³ ; `r_colorGradeSplit 1` (deux passes sous `glScissor`) | S | O |
| VQ-8 | `r_ext_alphaToCoverage` pour les étapes `GLS_ATEST_*` quand le MSAA est actif | S | O |
| VQ-1 | commande `preset classic\|enhanced\|ultra\|competitive\|movie` (nouveau `cl_presets.cpp`) + une ligne dans `assets/ui/jk2mp/setup.menu_patch` | S | O |
| BM-16 | `cl_perfOverlay 1/2` dessiné après `CL_CGameRendering` (cl_scrn.cpp:~489), police console, non-cheat | S | O |
| PX-6 | `cl_demoHideHud` : ignore les appels 2D du cgame, **uniquement si `clc.demoplaying`** | S | O |
| PX-16 | `r_fullscreen 2` (`SDL_WINDOW_FULLSCREEN_DESKTOP`) + Alt+Entrée | S | O |

Contenu des presets. La commande affiche chaque changement et ne fait qu'un seul `vid_restart`.

| preset | réglages |
|---|---|
| `enhanced` | `r_picmip 0`, `r_textureMode GL_LINEAR_MIPMAP_LINEAR`, aniso 16 (borné par le matériel), `r_ext_multisample 4`, `r_ext_alphaToCoverage 1`, `r_DynamicGlow 1` en taille auto (`r_DynamicGlowWidth 0`), `r_subdivisions 2`, `r_lodCurveError 1000`, `r_dlightMode 1`, `r_dlightPriority 1`, `cl_fovAspectFix 1` |
| `ultra` | `enhanced` + MSAA 8, `cl_autolodscale 0` (coûteux en CPU tant que la phase 4 n'est pas faite, l'overlay le montrera), `r_fbo 1`, `r_hdr 1`, `r_bloom 1` |
| `competitive` | glow coupé, `r_swapInterval 0`, `r_maxFrameLatency 1`, `r_dlightPriority 1` |
| `movie` | `enhanced` + `cl_aviFrameRate 60`, `cl_aviMotionJpegQuality 95`, `cl_aviMotionBlur 4`, `r_fbo 1`, `r_hdr 1`, `r_bloom 1`, `r_motionBlur 1` |
| `classic` | chaque cvar de la liste à son défaut moteur (`presetDefaults` dans src/client/cl_presets.cpp) |

Jamais touchés par un preset : `com_maxfps` (lié à la physique de saut), `snaps`, `rate`, `cl_timeNudge`, `r_flares` (code mort, tr_backend.cpp:712), `cg_shadows 2` (ramené à 1 hors mode developer, tr_backend.cpp:438).

**Avancement.**
- **Livré :** RB-2a (`r_dynamicGlowFinish`), VQ-4, RB-11b, VQ-3 (taille de glow auto ; le glow d'une vue miroir ou portail se limite au rectangle de sa surface, une vue sans objet lumineux saute la passe), VQ-2 (`r_colorGrade`, `r_saturation`, `r_contrast`, `r_vibrance`, `r_colorGradeSplit`), VQ-8 (`r_ext_alphaToCoverage`), VQ-1 (`preset`), BM-16 (`cl_perfOverlay`), PX-6 (`cl_demoHideHud`) et PX-16 (`r_fullscreen 2`, Alt+Entrée).
- **VQ-1, le menu :** Setup > Vidéo choisit le preset (avec sa description, appliqué par Apply Changes), une page Advanced règle les options opt-in (celles qui demandent un redémarrage attendent Apply Changes, et Discard les annule), et `cl_preset` donne le preset actif ou `custom`. `enhanced` ne règle plus que la largeur du glow à 0 (taille auto) : un profil réglé par l'ancien `enhanced` affiche `custom` jusqu'au prochain `preset enhanced`.
- **`preset` dans un script ou un bind :** le rendu redémarre une seule fois, avant que la frame suivante soit dessinée. Ce qui suit un `wait` tourne avec le preset, une chaîne de presets ne redémarre qu'une fois, une cvar latched réglée juste après le preset est appliquée avec lui, et Apply Changes ne fait qu'un `vid_restart`.
- **VQ-8, revue :** l'alpha-to-coverage garde l'herbe et les grilles pleines grâce à une copie de leurs textures à l'alpha accentué ; `r_ext_alphaToCoverage` est latched.
- **Vérifié en jeu à l'intégration :** une démo rejouée en timedemo donne avec `preset classic` la même vue 3D au pixel près que la base 0d90b42 ; seules les jauges animées du HUD changent, autant qu'entre deux lancements du même binaire. Dans les menus, choisir Ultra sur Setup > Vidéo puis Apply Changes donne `cl_preset ultra` avec un seul redémarrage.
- **Reste :** les critères 1, 3, 4 et 5 se mesurent sur ta machine après BM-3 et BM-4. Le critère 2 est tenu : `test_cl_presets` vérifie que `classic` remet chaque cvar à son défaut, et `smoke_client` que `classic` défait exactement `ultra`.

**Critère de fin.**
1. Avec toutes les nouvelles cvars à leur défaut, les images de référence sont identiques à celles de la baseline, à la tolérance près. Seule exception admise : les frames à 32 dlights (FE-2). Un test unitaire vérifie que `r_colorGrade ""` produit une LUT identique octet par octet.
2. `preset enhanced` puis `preset classic` ne laissent aucune différence dans `cvarlist` par rapport à un profil neuf.
3. Avec `r_DynamicGlow 1` sur bench_duel : médiane des fps au moins égale à la baseline, p99 pas pire. Gain attendu : +5 à 25 % quand CPU et GPU sont équilibrés, confiance moyenne.
4. L'étalonnage coûte moins que le bruit de mesure.
5. Un clip avant/après de 60-90 s est tourné avec `video` + `cl_demoHideHud`, puis publié.

### Phase 2 : Director's cut et vrais instruments (3-4 mois)
**Objectif.** Des outils de cinéma intégrés au moteur qui marchent sur toute démo et sous tout mod, sans toucher aux VM. Les points d'accroche existent : refdef à cl_cgame.cpp:855, listener son à :795, vue FX à :1067, usercmds générés en démo à cl_input.cpp:1002. En parallèle, mettre en place les instruments qui permettront de juger la phase 3.
**Ce que les joueurs verront.** Voler librement dans un vieux duel et tourner autour d'un blocage de sabres. Poser une trajectoire de caméra avec rampe de ralenti jusqu'au kill, puis exporter un MP4 en une commande. Un mode photo pour faire des fonds d'écran. Les serveurs peuvent enregistrer chaque match.

| id | titre | effort | compat |
|---|---|---|---|
| PX-7 | `demo_pause/speed/step`, timeline à l'écran, report de la fraction de ms pour un ralenti juste (common.cpp:2774-2790) | S | O |
| PX-4 | caméra libre `demo_freecam`, limitée à `clc.demoplaying`, scènes plein écran sans `RDF_NOWORLDMODEL` | M | O |
| PX-5 | images clés `cam_add/cam_play/cam_save` (Catmull-Rom + slerp + rampes de timescale), maths testées sous gtest | M | O |
| PX-12 | `screenshot_png`, readback asynchrone par PBO, libjpeg-turbo | S | O |
| PX-13 | `photomode` (gel + caméra libre + HUD masqué + PNG) | S | O |
| PX-9 | `video-pipe` vers ffmpeg ; `cl_aviPipeFormat` en `CVAR_VM_NOWRITE`, traité comme liste d'arguments, jamais passé à un shell | M | O |
| PX-10 | flou de mouvement à la capture par accumulation de sous-frames (version CPU) | M | O |
| BM-2 + BM-5 | commande `benchmark <demo> [runs]` (p50/p99/1 % low, CSV, sans plafond à 1000 fps) + compteurs `r_speeds 8` (draws, binds, états, raison de chaque flush) | M | T |
| BM-6 | temps GPU par `GL_ARB_timer_query` (`r_gpuTimers`) | M | O |
| BM-11/12 | CI : serveur dédié sans assets (BSP de 856 octets, 31 bots) + client headless (SDL offscreen + llvmpipe), les deux vérifiés par la recherche | M | – |
| SV-11 | `svrecord` / `sv_autoRecord` au format dm_15/dm_16 standard | M | S |

**Avancement.**
- **Livré :** PX-7, PX-4, PX-5, PX-12 (`screenshot_png`, captures relues en arrière-plan par PBO et images MJPEG encodées sur 4 threads avec `r_captureAsync`, `video` jusqu'à 4 fois plus rapide ; libjpeg-turbo écarté, son SIMD x86 demande NASM), PX-13 (`photomode`), PX-9 (`video_mp4` par ffmpeg), PX-10 (`cl_aviMotionBlur`), BM-2 + BM-5 (`benchmark`, `r_speeds 8`), BM-6 (`r_gpuTimers`), BM-11/12 (`smoke_server`, `smoke_client`, `smoke_render` sous Linux) et SV-11 (démos serveur).
- **PX-10 :** `cl_aviMotionBlur N` fait N frames de jeu par image vidéo et les moyenne dans une cible flottante, d'où un vrai flou de mouvement dans `video` et `video_mp4`. Le preset `movie` le met à 4.
- **BM-6 :** `r_gpuTimers 1` mesure le temps GPU de la frame, du glow et des passes post. Le résultat s'affiche dans `cl_perfOverlay` et entre dans les percentiles de `benchmark`. C'est l'outil pour vérifier les critères 2 et 3 de la phase 3 sur une vraie carte.
- **SV-11 :** `svrecord <client|all> [nom]` et `svstoprecord` (console du serveur ou rcon), plus `sv_autoRecord` (0 par défaut), enregistrent côté serveur la démo d'un client, bots compris, au format de la version du serveur (.dm_16 en 1.04, .dm_15 en 1.02 et 1.03). Les fichiers s'écrivent dans un thread à part. Le critère 4 est tenu : la relecture a rejoué six démos serveur jusqu'au bout sur le jk2mp.exe 1.04 d'origine, avec les mêmes nombres de frames que le client jk2mv, et des .dm_15 sur le 1.02a.
- **`video_mp4` sous Windows (PX-9) :** ffmpeg n'hérite plus que de son entrée (le tube, ou NUL) et de son journal. Avant, il recevait tous les handles héritables du jeu (27 dans un essai avec les assets retail), dont le socket UDP, chaque pk3 et qconsole.log. La liste de handles de Vista est chargée à l'exécution, donc rien ne change sous XP. `test_sys_spawn` tourne aussi sous Windows, avec un petit programme d'aide ; `test_sys_spawn_winxp` refait les mêmes tests sur le chemin XP.
- **Capture vidéo, revue :** le son de `video` et `video_mp4` suit l'horloge de la vidéo, donc un son démarre sur l'image où il est joué, quelles que soient les fps réelles (avant : jusqu'à 0,2 s de décalage selon les fps réelles). `tests/video/av_sync.py` le vérifie sur les assets retail. `cl_aviMotionBlur` s'arrête à 1000 frames de jeu par seconde, le ralenti ne donne plus de frames à -1 ms, et `cl_aviFrameRate` est lu au début de l'enregistrement. Pendant que ffmpeg finit, la fenêtre de `video_mp4` répond et compte les secondes.
- **Outils démo, revue :** `photomode` et `demo_freecam` partent de la vue du jeu au lieu de l'intérieur de la tête (et de la vue du chemin pendant `cam_play`), les allers-retours de caméra à 180° ne donnent plus de NaN ni de saut, et `benchmark` démarre même suivi d'autres commandes.
- **Vérifié en jeu à l'intégration :** une démo de ffa_bespin enregistrée par le client intégré, rejouée avec un chemin de 5 clés chargé par `cam_load` (ralenti à 0,5 sur un tronçon), `photomode`, `demo_freecam` et `video` (150 images à 30 fps) ; deux des 32 démos serveur d'une partie à 31 bots et un client (celle d'un bot, et celle du client, qui traverse un `map_restart`) rejouées jusqu'au bout par le client intégré et par le client de base, avec les mêmes nombres de frames.
- **Reste :** critère 1 (démos 1.02 et mods populaires, export MP4 : la machine de test n'a pas ffmpeg), critère 2 (aucun test scripté ne vérifie encore que chaque commande refuse d'agir hors démo) et critère 3 (écart entre runs, sur ta machine).

**Critère de fin.**
1. Une démo 1.02 (.dm_15) et une démo 1.04 (.dm_16), sous base et sous 2 mods populaires, sont rejouées en caméra libre avec un chemin d'au moins 5 images clés, une rampe de ralenti et le HUD masqué, puis exportées en MP4 en une commande. Dérive audio inférieure à une frame sur 2 minutes.
2. Un test scripté prouve que chaque commande caméra, HUD ou step refuse d'agir hors `clc.demoplaying`.
3. `benchmark` donne un écart entre runs inférieur à 3 %, et les compteurs `r_speeds 8` sont identiques sur deux runs de la même démo.
4. Une démo issue de `svrecord` se lit sur un client 1.04 stock.

### Phase 3 : la lumière nouvelle génération (4-6 mois)
**Objectif.** Une seule nouvelle brique GL : une cible FBO et un gestionnaire de programmes intégrés (ARB d'abord, GLSL 1.20 en option, chaînes C embarquées donc compatibles sv_pure). Elle se rembourse en supprimant des copies plein écran : 1 par frame par défaut, 3 en pleine résolution + 5 en résolution de flou avec le glow (tr_backend.cpp:1046, 1065, 1083, 1614, 1633, 1326). Ce budget dégagé finance ensuite les effets.
**Ce que les joueurs verront** (preset `ultra`). Des sabres qui brûlent et débordent de lumière, plus de bandes de couleur dans le brouillard et les couloirs sombres, des taches de lumière rondes et lisses au lieu de triangles baveux, toutes les lumières visibles allumées même dans le chaos, et une image supersamplée sans scintillement. En réglage par défaut : la même image, un peu plus vite.

| id | titre | effort | compat |
|---|---|---|---|
| VQ-5 | FBO scène + gestionnaire de programmes, `r_fbo 0` par défaut, le chemin par copies reste le repli | M (prévoir 1 mois) | O |
| VQ-6 | scène RGBA16F, tonemapping ACES/Hable, bloom à seuil qui partage le flou du glow | M | O |
| VQ-7 | `r_renderScale` / SSAA, captures et AVI supersamplés (le découplage VM/drawable existe déjà, cl_main.cpp:4096-4100) | S | O |
| RB-9 | `r_dlightMode 1` : dlights par pixel en ARB fp, sans FBO (**peut démarrer dès la phase 2**) | M | O |
| FE-9 | `r_dlightPriority` : tri, frustum et PVS pour garder les 32 dlights qui comptent | M | O |
| VQ-11 | flou de mouvement accumulé dans un FBO flottant | M | O |
| VQ-2b | étalonnage appliqué avant le HUD (la v1 teinte aussi le HUD, cl_scrn.cpp:503) | S | O |

**Avancement.**
- **Livré :** VQ-5, VQ-6, VQ-7, VQ-11, RB-9, FE-9 et VQ-2b. Hors tableau : PX-3 (`cl_fovAspectFix`, repris des idées écartées du §8). 
- **VQ-5 et VQ-6 :** `r_fbo`, `r_hdr`, `r_bloom`, `r_exposure` (src/renderer/tr_postfx.cpp), dans les presets `ultra` et `movie`. `r_fbo 1` supprime la copie plein écran de la passe gamma et toutes les copies du glow :
  - les objets lumineux se dessinent dans leur propre cible, qui partage la profondeur de la scène ;
  - le flou alterne entre deux petites cibles 16 bits ;
  - la scène n'est plus redessinée ;
  - sous llvmpipe en 640x480 : glow à 4,5 ms au lieu de 9,9 ms, temps GPU de la frame à 6,9 ms au lieu de 13,4 ms (`r_gpuTimers`). Le critère 2 reste à mesurer sur une vraie carte.
- **Tonemapping :** c'est une épaule exponentielle au-dessus de 0,8 × blanc, appliquée à la fin de la vue 3D, avant le HUD. Je l'ai préférée à ACES pour que l'image d'origine reste intacte sous le genou.
- **Revue du rendu sous `r_fbo 1` :** le glow ne s'éclaircit plus aux bords de l'écran et ne laisse plus de fantôme, ses objets MSAA tiennent en 8 bits, l'étalonnage suit la vraie passe gamma, son trait de séparation reste dans la vue, et le flou vidéo sans textures flottantes accumule en 16 bits.
- **VQ-7 :** `r_renderScale` (0,5 à 2, avec `r_fbo 1`) dessine toute la frame, HUD et console compris, à la taille de la fenêtre fois l'échelle (supersampling à 2, plus léger sous 1), puis la ramène à la taille de la fenêtre avant le swap. Captures et vidéos sortent à la taille de rendu, avec des tampons pris sur le tas (`r_screenshotWindowSize 1` : captures à la taille de la fenêtre, telles qu'affichées) ; bloom, texte et overlay gardent leur taille à l'écran. L'échelle 1 reste identique au pixel près, `smoke_render` vérifie 2, 1,5 et 0,5, image affichée comprise. En 1280x720 sur RTX 4080 (HDR, bloom, MSAA 4x, glow), le temps GPU médian passe d'environ 0,5 ms à 1 à 0,8 ms à 2.
- **RB-9 :** `r_dlightMode 1` (src/renderer/tr_shade.cpp), activé par le preset `enhanced`. Le fragment program reproduit la forme du halo classique, mais rond et sans la traînée verticale. `smoke_render` le vérifie. Sans GL_ARB_fragment_program (GeForce 3/4 Ti, Radeon 8500-9250) ou si un programme est refusé, le journal le dit et les lumières classiques restent (vérifié sous llvmpipe en masquant l'extension). Les surfaces à deux faces (herbe de ffa_yavin) reçoivent la lumière des deux côtés, comme avec le mode classique.
- **FE-9 :** `r_dlightPriority 1`, en opt-in (0 par défaut, 1 dans les presets `enhanced`, `ultra`, `competitive` et `movie`). Au-delà de 32 lumières, chaque scène garde les 32 qui comptent le plus, au lieu des 32 premières ajoutées. Une hystérésis (src/renderer/tr_dlightselect.cpp, test unitaire `test_tr_dlightselect`) empêche les sabres proches du seuil de clignoter. Quand la scène a une entité miroir ou portail (duel_hangar), même hors de vue, les lumières derrière le joueur restent candidates. `testscene ... dlights` crée ce cas et `smoke_render` le vérifie.
- **VQ-2b :** avec `r_fbo 1`, l'étalonnage passe dans une table 3D appliquée à la fin de la vue 3D, avant le HUD. La passe gamma garde la table classique.
- **PX-3 :** `cl_fovAspectFix 1`, la correction Hor+ du champ de vision en écran large, dans le preset `enhanced`. Un cgame qui a `cg_fovAspectAdjust` (MVSDK, dont les modules de base de jk2mv) élargit lui-même la vue et y place le viseur dynamique ; pour les autres, c'est le moteur qui élargit la scène, en gardant la déformation sous l'eau.
- **VQ-11 :** `r_motionBlur 1` (avec `r_fbo 1`, 0 par défaut, 1 dans le preset `movie`, ligne Motion Blur de Setup > Video > Advanced) mélange la vue 3D aux précédentes dans une cible flottante, chaque image avec le poids 1 − exp(−dt / `r_motionBlurTime`) (12 ms par défaut), dt étant le temps de jeu depuis la précédente. La traînée s'efface donc au même rythme à 60, 125 et 250 fps, dans les vidéos et au ralenti (le client transmet au renderer la fraction de milliseconde que l'horloge du jeu laisse de côté). Une démo en pause suit le temps réel, ou celui de la vidéo pendant un enregistrement : deux vidéos de la même démo sont identiques au bit près. Un tramage évite que l'arrondi de la cible 16 bits laisse un fantôme quand le poids est petit. Le HUD reste net ; le mélange repart à zéro après une coupe (plus de 256 unités ou plus de 90° d'un coup). `cl_aviMotionBlur` le remplace dans ses vidéos. Coût GPU sur la RTX 4080 : environ 0,03 ms en 1080p et 0,14 ms en 4K ; avec MSAA 4x et sans autre effet de fin de vue s'ajoute une résolution MSAA, soit 0,1 à 0,2 ms en 1080p et 0,25 ms en 4K.
- **Banc d'essai sans assets :** la commande `testscene` et la salle de test de ci_box. La scène prend la place du menu principal plein écran des menus retail ; Échap ou `testscene off` ramène le menu et arrête la vidéo en cours. Le test CI `smoke_render` vérifie :
  - `r_fbo 1` identique au pixel près, avec et sans glow ;
  - le halo du bloom et le halo resté rouge en HDR ;
  - les dlights par pixel et la priorité au-delà de 32 ;
  - l'étalonnage avant le HUD ;
  - la vidéo de la scène qui tourne (`spin`) ;
  - `r_renderScale` à 2, 1,5 et 0,5 ;
  - l'absence d'erreur GL avec tous les effets et le MSAA.
- **Vérifié à l'intégration :** `smoke_render` passe aussi contre le build Windows (vraies fenêtres, OpenGL du GPU). En jeu, `preset ultra` avec `r_renderScale 1.5` rend en 960x720 avec MSAA 8x, HDR et bloom, et l'affiche en 640x480.
- **Reste :** les critères 2, 3 et 5 à mesurer sur une vraie carte (avec `r_gpuTimers`) ; le critère 1 attend les références de la phase 1 ; le critère 4 n'est vérifié qu'à la main, pour `r_dlightMode` (extension masquée sous llvmpipe).

**Critère de fin.**
1. `r_fbo 0` reste identique bit à bit aux références de la phase 1. `r_fbo 1` sans effet est identique à la tolérance près, captures et AVI compris.
2. Glow actif en 1440p : le temps GPU sur bench_duel est plus bas avec `r_fbo 1`.
3. HDR + bloom coûtent au plus 1 ms GPU en 1440p sur une carte dédiée milieu de gamme, au plus 2,5 ms sur un iGPU.
4. Sans extension, repli propre avec un avertissement dans `gfxinfo`. Testé sous llvmpipe en CI.
5. `r_dlightMode 1` : CPU backend −5 % ou mieux dans une grosse baston. `r_speeds 4` compte les mêmes sommets dans les deux modes (le tri des triangles par sommet reste) : c'est le temps qui doit baisser, pas `c_dlightVertexes`.

### Phase 4 : les grosses bastons à pleine qualité (5-8 mois, deux pistes parallèles)
**Objectif.** Garder `ultra` fluide à 32 joueurs et rendre le serveur mesurable et robuste, sans toucher aux constantes de protocole. La piste serveur peut démarrer dès la fin de la phase 0 si l'envie t'en prend.
**Ce que les joueurs verront.** Des 1 % low nettement meilleurs en FFA/CTF chargés, surtout sur portable, iGPU, écran 240 Hz et ARM. Des modèles en LOD0 à toute distance. Un tick serveur à 40 Hz en opt-in, des connexions plus rapides, et plus d'expulsions « Server command overflow ».

**Piste client.** Tout ce qui touche Ghoul2 doit rester bit-exact, car tr_ghoul2.cpp est aussi compilé dans le dédié et les points d'attache du sabre font le gameplay.

| id | titre | effort | compat |
|---|---|---|---|
| FE-16 | tests de référence Ghoul2 (GLA/GLM synthétiques) + micro-benchmarks : **porte d'entrée** de tout ce qui suit | M | T |
| FE-17 | `-ffp-contract=off` explicite (GCC est en `fast` en gnu++11) + option LTO | S | T |
| FE-1 | arène par frame pour `CRenderableSurface` (corrige aussi la fuite glow + `RDF_NOWORLDMODEL`) | S | T |
| FE-3, FE-4, FE-5 | caches bit-exacts, SIMD des matrices d'os + port NEON du skinning, skinning une seule fois par frame | M×3 | T |
| RB-4 → RB-3 | alléger les appels GL par batch ; agrandir `tess` **seulement si** `r_speeds 8` montre des flushes par débordement | S | T |
| RB-5 | `r_vbo 1` : monde statique en VBO (GL 1.5 fixe, repli par batch, patches LOD restés sur CPU) : **écrit, mesuré, pas intégré** (voir l'avancement) | L | O |
| RB-11a | `r_maxFrameLatency` via ARB_sync | S | O |

**Règle pour FE-3, FE-4 et FE-5 : les tests de référence Ghoul2 (FE-16).**
- `test_ghoul2` fait tourner le vrai code Ghoul2 (squelettes, attaches, collision, skinning, `RB_SurfaceGhoul`) par l'API des VM, sur des modèles GLA/GLM synthétiques et sur Kyle si l'assets0.pk3 retail est trouvé (`JK2MV_TEST_BASE`). Chaque résultat est haché au bit près et comparé à une valeur relevée sur le code d'origine.
- Une optimisation ne change aucune valeur, sur x86-64 et sur ARM64. Si un test casse, `G2_DUMP_DIR=<dossier>` avant et après le changement, puis un diff des deux dossiers montre le premier nombre qui bouge.
- FE-3 : les caches rendent exactement les mêmes os, y compris les matrices périmées des os qu'aucune surface n'utilise plus (surfaces coupées, `G2_SetRootSurface`), que le lissage et l'unsquash du client modifient encore à chaque frame : `ClientStaleBones` casse si l'on « corrige » la garde morte `if (!boneUsedList)`. Un cache par modèle sépare aussi deux instances du même modèle dans une frame (`TwoInstancesOneFrame` : surfaces, skin, animation et LOD différents), et une instance dessinée dans deux vues de LOD différents (`OneInstanceTwoViews`). Un cache des shaders d'un skin dépend aussi du modèle (`SharedSkin` : un skin pour le personnage et son accessoire).
- FE-4 : les valeurs `skin/scalar` valent partout, `skin/sse2` sur x86 seulement. Une version NEON qui associe les sommes comme SSE2 doit retrouver les valeurs `skin/sse2` : l'ajouter au test à côté des deux noyaux existants. Les matrices d'os en SIMD gardent l'ordre des opérations scalaires.
- FE-5 : le test appelle `RB_SurfaceGhoul` deux fois par surface et par frame (passe glow), ombres comprises, et compare chaque appel au noyau : le cache rend les mêmes bits à chaque passe, suit les os d'une frame à l'autre et ne confond pas deux instances qui dessinent les mêmes surfaces de maillage, ni les deux LOD d'une instance dans une même frame.
- `bench_ghoul2` (ns par os et par vertex, meilleur de 7 passes) se lance avant et après, même build, machine au repos.
- Seul un changement voulu met à jour une valeur, et son commit dit pourquoi (`G2_GOLDEN_PRINT=1` imprime la table).

**Piste serveur.**

| id | titre | effort | compat |
|---|---|---|---|
| BM-7 | `serverstats` + `sv_statsLog` (µs par étape, frames de rattrapage) | M | S |
| BM-8/9 | rampe de bots (voir §5) + `sv_benchBotSnapshots` | S | S |
| SV-3 | anneau d'entités de snapshot dimensionné par cvar, en puissance de deux | S | S |
| SV-2 | Huffman par tables (sortie identique bit à bit) | S | S |
| SV-5 | envoyer les fragments dès que le rate le permet | M | S |
| SV-13 | comptage des usercmds par client, `sv_maxUsercmdRate` opt-in | S | S |
| SV-7 (1)(2) | boîte de trace coupée au point d'impact monde, unlink en O(1) | S | S |
| SV-14b | preset `competitive` à 40 Hz, documenté avec son coût | S | S |
| BM-13/14 | soak ASan/UBSan + nombre d'instructions Callgrind par `SV_Frame` en CI | M | – |

**Avancement.**
- **Piste client :**
  - FE-17 : `-ffp-contract=off` explicite pour GCC et Clang, plus l'option CMake `UseLTO` (qui se configure aussi avec CMake 3.9 à 3.11).
  - RB-11a : `r_maxFrameLatency` (fences ARB_sync), à 1 dans le preset `competitive`.
  - FE-1 : les surfaces Ghoul2 rendues viennent d'une arène par frame ; pleine, elle ne laisse tomber que le drawsurf.
  - FE-16 : tests de référence Ghoul2 au bit près (`test_ghoul2`, 24 tests dont 3 sur le Kyle retail avec `JK2MV_TEST_BASE`) et micro-benchmarks (`bench_ghoul2`), voir la règle ci-dessus. Les valeurs n'ont pas encore tourné sur les CI Linux, macOS et v141_xp.
  - FE-3 : caches au bit près dans Ghoul2, un jeu par modèle d'instance (`g2ModelCache_t`, ghoul2_shared.h). Chacun est comparé à ce dont il dépend avant de servir :
    - la liste d'os utilisés et les surfaces de bolts, gardées jusqu'à un changement de maillage, de surface racine, de surfaces coupées ou de bolts ; plus de parcours de la hiérarchie ni de `Z_Malloc` à chaque squelette, serveur compris ;
    - les dernières images d'animation décompressées de chaque os (4 par os, environ 16 Ko pour un humanoïde) ;
    - la surface de skin qui donne son shader à chaque surface, au lieu d'un `strcmp` par entrée du skin à chaque frame ;
    - le handle de `mFileName`. `RE_RegisterModel` ne marque un modèle comme utilisé par le niveau qu'au chargement, jamais quand il est déjà connu : le cache n'y change rien ;
    - sans cache : `G2API_GetBoltMatrix` ne recalcule plus sa rotation fixe ni une matrice monde identique, et les os surchargés ont un index par construction.
  - `G2Cache_NewGeneration` périme tout d'un coup : `R_ModelInit`, `R_SVModelInit`, `R_InitShaders` et `R_InitSkins` l'appellent, puisqu'un nouveau modèle, shader ou skin peut reprendre l'adresse d'un ancien. Une copie d'instance part sans rien en cache.
  - Ne pas sauter de reconstruction de squelette dans une même frame : ce n'est pas au bit près, car chaque reconstruction multiplie la matrice des os `BONE_ANGLES_REPLACE` par `matrixScale` et le lissage du client mélange avec le squelette précédent.
  - Ce qui vérifie FE-3 : les 32 tests de `test_ghoul2`, dont 8 scènes `Cache*` qui changent ce dont chaque cache dépend, comparées à des valeurs relevées sur le code d'avant et à une seconde passe sans cache ; les 8 de `test_ghoul2_cache` (quand un cache sert, quand il se reconstruit). Aucun test ne passe par les quatre appels du renderer (le harnais ne lie pas ces fichiers). En jeu, quatre démos rejouées en timedemo (755 images, dont une mêlée de bots au sabre) sont identiques au bit près à celles du code sans ces caches, hormis une icône animée en temps réel sur la dernière image d'une démo, qui change aussi entre deux passages du même binaire.
  - Mesures de FE-3 : `bench_ghoul2` sur Kyle, médiane de 5 passes alternées, contre 03d3d78 qui avait déjà la liste d'os et les shaders de skin en cache : `G2_ConstructGhoulSkeleton` −33 %, `R_AddGhoulSurfaces` −16 %, `G2_TransformGhoulBones` −18 %, lignes non touchées à ±4 %. Contre le code d'origine, sur un serveur local avec 20 bots au sabre : temps Ghoul2 par frame hors skinning −42 %.
  - RB-5 : écrit et juste (1 200 images de huit démos identiques au bit près), mais sans gain, donc laissé hors de `master`. Sur RTX 4080, dessiner le monde coûte 70 à 220 µs par frame sur 1,3 à 4 ms ; le VBO en enlève 0 à 45, et les timedemos bougent de −4 à +2,5 %, dans le bruit. Une partie des surfaces reste de toute façon sur le chemin classique (dlights, tcMod, couleurs calculées). À reprendre seulement si une carte bien plus chargée ou un GPU plus lent montre l'inverse avec `r_speeds 9`.
  - Le profil (échantillonnage de la pile, mêlée de bots au sabre) a montré d'autres postes :
    - `R_MarkFragments`, les ombres rondes et les traces de sabre projetées sur le monde, prenait 13 % du thread principal : chaque triangle de chaque courbe des feuilles touchées passait par sa normale et le découpage. Ceux dont les trois points sont derrière un même plan sont maintenant sautés, et les courbes entières par leur boîte ;
    - `CM_TracePointThroughPatchCollide` calculait tous les plans d'une courbe avant de regarder ses facettes ; il ne calcule plus que ceux qu'une facette demande ;
    - les deux rendent les mêmes bits (`test_tr_marks`, `CmPatch` dans `test_sv_world_clip`, 750 images de cinq démos). Timedemo de la mêlée : +22 % (230 à 282 fps, médiane de 3 passages alternés) ; +2 % sur des cartes sans combat.
  - Restent FE-4, FE-5 et RB-4 → RB-3.
- **Piste serveur :**
  - SV-2 : le Huffman du netchan passe par des tables (src/qcommon/huffman.cpp). L'arbre ne change plus après `MSG_initHuffman`, donc chaque octet a un code fixe de 2 à 11 bits : une table de codes l'écrit d'un coup, une table de 2048 entrées le lit sur les 11 bits suivants. La sortie reste identique bit à bit (`test_qcommon_huffman` compare avec l'ancien code, `bench_huffman` mesure), les clients et serveurs d'avant marchent avec les nouveaux. Deltas de snapshot écrits 2,6 fois plus vite, lus 1,7 fois plus vite. Le `bloc` statique partagé a disparu, comme SV-8 le demandait.
  - SV-3 : `sv_snapshotEntityBudget` (128 par défaut, 64 = l'ancien anneau d'un dédié à 8, 16 ou 32 slots) dimensionne l'anneau d'entités des snapshots, arrondi à une puissance de deux et indexé par un masque. Avec 31 bots à `sv_fps 40`, l'ancien anneau ne gardait par moments que 0,6 s de snapshots, contre 1,4 s avec 128 : toute la fenêtre de delta d'un client à 20 snapshots/s, pour 37 Mio à 32 slots au lieu de 18,5. Un serveur local a maintenant le même anneau qu'un dédié.
  - SV-7 : (2) est livré, `SV_UnlinkEntity` sort l'entité de son secteur en O(1) sans changer l'ordre des listes. (1) est abandonné : arrêter la recherche d'entités de `SV_Trace` au point d'impact monde change des traces, car le jeu déplace les sabres sans les relier et certaines brosses de bmodel dépassent les bornes de leur modèle ; la variante exacte ne fait rien gagner de mesurable (0 à 0,4 % de la frame avec 31 bots). Le commentaire de `SV_Trace` dit pourquoi.
  - BM-7 : `serverstats [secondes]` et `sv_statsLog 1` (µs par étape avec p95 et p99, frames de rattrapage, snapshots complets et de repli, svstats.csv dans fs_homepath).
  - SV-13 : `clientstats` (par client et par seconde : paquets, usercmds exécutés et écartés, temps dans `GAME_CLIENT_THINK`), `sv_maxUsercmdRate` (0 par défaut, 500 au minimum ; garde les usercmds les plus récents de chaque paquet) et réponses `disconnect` aux adresses inconnues limitées à 10 par seconde et par adresse.
  - BM-8/9 : `tools/bench/svramp.py` lance le dédié, ajoute les bots par paliers (0, 8, 16, 24 puis 31) et lit `serverstats` par rcon à la fin de chaque palier ; il écrit un CSV par palier et les lignes de `sv_statsLog` de chaque palier, remesure un palier perturbé (frames perdues, machine saturée) et dit où le p99 franchit 25, 50 et 100 % du budget. `sv_benchBotSnapshots 1` (0 par défaut, jamais sauvegardée) encode aussi le snapshot de chaque bot comme pour un client humain, au rythme de ses snaps et en delta du précédent, et le compte dans `serverstats` sans l'envoyer : 14 à 18 µs par snapshot. `test_sv_snapshot_bench` compile le vrai sv_snapshot.cpp.
  - SV-14b : les réglages d'un serveur à 40 Hz (`sv_fps 40`, `sv_maxSnaps 40`, `sv_enforceSnaps 1`, `sv_minRate 50000`) et leur coût mesuré sont dans CVARS.rst (`sv_fps`).
  - Correctifs Windows trouvés en mesurant : sous Windows 11, un dédié qu'on ne voit pas (console cachée ou réduite, service) garde sa résolution de minuteur de 1 ms, que Windows ignorait (pas de 15,6 ms : frames d'un serveur à 40 Hz jusqu'à 15 ms en retard, 790 frames de rattrapage sur 1086 à 125 Hz sans joueurs) ; la console ne plante plus quand sa sortie est redirigée ; elle ne perd plus de touches (une frappe rapide abîmait la moitié des lignes, un collage de cinq lignes n'en lançait qu'une) et le jeu ne l'interroge plus que toutes les 10 ms, au lieu de chaque `Com_Milliseconds` (un sixième de la frame d'un client lancé depuis un terminal).
  - SV-5 : `sv_fastFragments` (1 par défaut) envoie les fragments d'un message de 1300 octets ou plus (gamestate, gros snapshot, blocs de téléchargement) dès que le rate du client le permet, entre les frames serveur aussi, au lieu d'un par frame ; les paquets ne changent pas. Avec 31 bots sur ffa_bespin, le gamestate (7,6 Ko, 6 fragments) arrive en 75 à 80 ms au lieu de 1,1 à 1,2 s à rate 90000 (critère 5 tenu), en 270 à 330 ms au lieu de 1,3 à 1,4 s à rate 25000 ; à rate 90000, des snapshots de 2 Ko arrivent 20 fois par seconde au lieu de 10 (`sv_fps 20`) ou 13 (`sv_fps 40`). Mesuré avec le relais UDP de tests/net/netchan_timing.py.
  - Restent BM-13/14 et l'écriture de `sv_statsLog` hors de la frame : sur un disque partagé très chargé, sa ligne de chaque seconde a bloqué des frames jusqu'à 11 s (le thread d'écriture des démos serveur de SV-11 s'y prêterait).
- **Mesures, sur une machine partagée par une quinzaine de processus :** à 31 bots, ffa_bespin, `sv_fps 40`, avec un client humain, 6,2 à 6,8 ms par frame en moyenne et un p99 de 7,3 à 8,1 ms (29 à 32 % du budget), dont 4,2 à 4,5 ms d'IA des bots ; aucune frame hors budget, aucun snapshot de repli, une seule frame de rattrapage (celle du `map_restart`). Les mesures de la branche BM-7 donnaient un p99 de 50 % à plus de 100 % du budget selon la charge des autres processus. Le critère 4 (p99 sous 25 %) n'est donc pas tenu ; il se juge sur une machine dédiée.
- **Rampes de bots (svramp.py, `sv_benchBotSnapshots 1`, serveur en priorité au-dessus de la normale, même machine) :** à 31 bots sur ffa_bespin et ffa_ns_streets, une frame coûte autant à 40 Hz qu'à 20 Hz (médiane de 7,1 à 7,7 ms contre 7,1 à 8,0 ms : les bots pensent et bougent à chaque frame), donc le serveur est occupé deux fois plus (28 à 31 % d'un cœur contre 14 à 16 %). p99 de 8,9 à 10,4 ms à 20 Hz (18 à 21 % du budget), de 8,6 à 9,3 ms à 40 Hz compétitif (34 à 37 %) et de 14,5 ms quand la machine était occupée à 90 % ; aucune frame en retard ni snapshot de repli dans les rampes propres. Snapshots par client : 9,3 à 9,5 Ko/s à 20 Hz, 14 à 18 Ko/s à 40 Hz. Le p99 ne franchit le budget dans aucune rampe à 20 ou 40 Hz ; il passe 25 % du budget vers 21 à 23 bots à 40 Hz. À 125 Hz (8 ms), il franchit le budget vers 28 bots (8,8 ms à 31 bots). Sans le banc, les binaires de la base et ceux-ci donnent les mêmes frames.

**Critère de fin.**
1. Les références Ghoul2 sont bit-exactes sur x86-64 et ARM64 après chaque PR.
2. Sur ta démo 32 joueurs, preset CPU-bound : −30 % de µs Ghoul2 par joueur visible, p99 −15 %.
3. `r_vbo 1` : au moins 60 % des batches monde servis par VBO, CPU backend −25 %. Sinon, `r_vbo` reste à 0 et on arrête cette piste.
4. 31 bots, `sv_fps 40` : zéro frame de rattrapage, zéro snapshot complet de repli, p99 sous 25 % du budget.
5. Gamestate livré en moins de 250 ms à rate 90000 (contre au moins 650 ms aujourd'hui).
6. Quand tout ça est tenu, `cl_autolodscale 0` passe dans `enhanced`.

**Après la phase 4, à la carte** selon les réactions de la communauté : météo modernisée (FE-13), flares par occlusion queries (FE-12), recherche dans les démos (PX-8, puis PX-20 et PX-22), manettes et gyro avec mise à jour de SDL (PX-15), liens `jk2mv://` (PX-18), particules douces (VQ-12), packs HD (VQ-14).

### Phase 5 : en prendre plein les yeux (cap choisi par le propriétaire le 2026-12-30, avec la 1.05 en parallèle)

On enrichit notre renderer par étapes visibles, toutes en option, au lieu de porter `rd-rend2` d'OpenJK : 62 fichiers (environ 1,9 Mo) liés au Ghoul2 de Jedi Academy, 157 fonctions exportées contre 86 chez nous. Le port perdrait au départ nos ajouts et changerait peu l'image sans nouvelles textures.

1. **Fait : `r_dlightMode 2`**, activé par `ultra` et `movie`. Les sabres éclairent la pièce sur toute leur lame et trois fois plus loin, les personnages sont éclairés par pixel, les surfaces ont du relief et des reflets tirés de leur texture (src/renderer/tr_lightpass.cpp en GLSL 1.20, tr_lightreach.cpp pour les calculs). Coût mesuré sur RTX 4080 en 1080p : 204 à 181 fps dans la plus grosse mêlée.
2. **Fait : les ombres portées des sabres**, `r_dlightShadows` (4 lumières par défaut, 8 dans `movie`, 0 pour les couper). Les lumières qui comptent le plus dans la vue dessinent ce qu'elles voient autour d'elles dans six carrés d'une texture de profondeur (src/renderer/tr_lightshadow.cpp, calculs et tests dans tr_shadowcube.cpp) ; le programme des lumières y cherche quelle part de la lame chaque pixel voit, d'où des ombres nettes au contact et plus douces au loin. Murs, portes, personnages et grilles arrêtent la lumière : elle ne traverse plus les murs fins. Coût mesuré sur RTX 4080 en 1080p : 215 à 185 fps dans la plus grosse mêlée ; c'est le processeur qui limite, et les sommets partent une seule fois pour toutes les lumières. Une ombre peut annoncer un adversaire avant qu'on le voie : c'est un choix de rendu, hors de `competitive`.
3. Puis le relief sous l'éclairage fixe, les reflets des sols, et un script local qui agrandit les textures (le dépôt est public : le script, jamais les textures).

Essayé sur un prototype : l'ombrage des recoins (SSAO) ne se voit presque pas, le relief sous l'éclairage fixe reste discret.

### Piste 1.05 (à part, au choix du serveur)
Un protocole 17 négocié, aux limites relevées (64 joueurs, plus d'entités, de modèles et de sons). Il demande un fork de mvsdk et laisse les 1.02-1.04 intactes. La conception et les étapes sont dans [PROTOCOL-1.05.md](PROTOCOL-1.05.md).
- **Décisions du propriétaire** (§7) : on relève toutes les limites, un serveur 1.05 refuse les clients 1.02-1.04, et le gameplay du mode 1.05 peut changer (liste à arrêter avant l'étape 3).
- **Livré, étape 1** (§8) : le moteur lit les limites du protocole courant à l'exécution (`qcommon/mv_limits.h`), toujours 32 joueurs et 1024 entités pour tous les protocoles, sans changer le comportement. Le vérifient : le recensement des symboles de limite (ctest `limits_census` et `limits_census_selftest`), le contrôle de repliement (`tests/limits/verify_fold.py` : mêmes objets que la base, sauf les deux de botlib attendus), des tests qui figent les valeurs 1.02-1.04 (sentinelles, numéros d'entité, octets des démos, `sv_maxclients`), et les gardes `MV_ASSERT_LEGACY_*` qui arrêtent la compilation aux endroits encore figés dès qu'un maximum change.
- **Livré ensuite :** les numéros faux qu'un module de jeu peut passer (entités, joueurs, bots) sont refusés ou ignorés, avant qu'une limite grandisse (§8, « La règle »).
- **Reste :** l'étape 2, le protocole 17 côté moteur, dont la liste est au §8 (« Pour l'étape 2 ») : maximums relevés, endroits des gardes rendus par protocole, `sv_maxclients` borné après le choix de la version, configstrings par protocole, structure de l'API MV niveau 5.

## 4. Premier jalon concret

Avant tout code (toi, un week-end) : BM-3 et BM-4, décrits au §5.

1. **PR 0, BM-17 (une soirée).** `build.yml:179` passe en `windows-2022`, `:263` en `macos-13` ou `macos-14`. Ajouter à `tests.yml` un job qui compile vraiment `jk2mvded`.
2. **PR 1, trois correctifs pour l'amont (une soirée, trois commits).**
   - tr_world.cpp:752 : `if ( tr.refdef.num_dlights >= MAX_DLIGHTS ) { ...; dlightBits = 0xFFFFFFFF; }`.
   - cl_avi.cpp:433 : tester `s_UseOpenAL` et retirer la piste audio avec un avertissement.
   - sv_main_frame.h:76 : borner `sv_fps` à 1000, ce qui ne change rien pour qui reste en dessous.
3. **PR 2, cadence du glow.**
   - Supprimer le `qglFinish()` de tr_backend.cpp:1059, derrière `r_dynamicGlowFinish` (défaut 0). Le `g_bTextureRectangleHack` des vieux pilotes ATI en est probablement la raison historique.
   - Ajouter `&& !backEnd.viewParms.isPortal` à la condition de la ligne 1040. Cela change les miroirs quand le glow est actif : valider avec une image de référence sur une map à miroir.
4. **PR 3, passe gamma.**
   - Dans `R_BindGlowImages` (tr_image.cpp:2816-2823), allouer `sceneImage` en `GL_RGBA8`.
   - Remplacer `qglCopyTexImage2D` par `qglCopyTexSubImage2D` à tr_backend.cpp:1326. Le redimensionnement passe déjà par `R_UpdateImages` (tr_image.cpp:2905).
   - Mesurer sur iGPU en 4K.
5. **PR 4, `r_colorGrade`.**
   - Dans la branche post-process de `R_SetColorMappings` (tr_image.cpp:2975-2995), remplacer `gammaCorrected[x/y/z]` par `grade(x,y,z)` calculé avant gamma et overbright.
   - Étendre le test de reconstruction de tr_cmds.cpp:386-390 aux nouvelles cvars.
   - Test unitaire : un grade vide produit une LUT identique octet par octet.
   - Ensuite : `r_colorGradeSplit`, VQ-3a, VQ-8, `preset`, l'overlay.

## 5. Ce qu'il faut mesurer et comment

**Client (Windows, assets retail)**

- **Installation.**
  - Un build portable RelWithDebInfo par version testée, dans `C:\jk2bench\builds\<tag>\`, avec assets0/1/2/5.pk3 copiés dans `base\`.
  - Un profil commun : `+set fs_homepath C:\jk2bench\home`.
  - Vsync coupée, overlays (Steam, Discord) coupés, plan d'alimentation « Performances élevées ».
- **Démos de référence, 120 s chacune, figées avec leur SHA-256 pour toute la durée du projet.**
  - `bench_ffa` : ffa_bespin, environ 12 bots ajoutés avec `addbot <nom> 4` espacés, en spectateur avec `follow`.
  - `bench_ctf` : ctf_yavin.
  - `bench_duel` : sabres en gros plan.
  - En plus : une démo d'un vrai serveur public chargé et une .dm_15 en 1.02.
- **Presets de mesure.** Les cvars latched passent en `+set`, car un `+exec` n'est appliqué qu'après `R_Init`.
  - CPU-bound : `+set r_mode -1 +set r_customwidth 640 +set r_customheight 480`.
  - Classique : 1080p, réglages par défaut.
  - GPU-bound : 4K, `r_ext_multisample 4`, aniso 16, `r_DynamicGlow 1`.
- **Lancement.** Un processus par run, 1 run de chauffe + 5 runs mesurés :
  `Start-Process -Wait jk2mvmp.exe -ArgumentList '+set fs_homepath C:\jk2bench\home +set logfile 2 <preset> +set timedemo 1 +set nextdemo quit +demo bench_ffa'`
  - `nextdemo quit` fonctionne : `CL_NextDemo` exécute la commande avant le longjmp (cl_main.cpp:675-689). En revanche, enchaîner `demo x` via `nextdemo` serait tué par `CL_Disconnect_f`.
  - Après chaque run, copier `qconsole.log`, qui est tronqué à chaque démarrage, et y lire la ligne `(\d+) frames, ([\d.]+) seconds: ([\d.]+) fps`.
- **Percentiles.** PresentMon ou CapFrameX en attendant `benchmark` (phase 2). Vérifier que le CSV n'est pas vide sur un jeu OpenGL.
- **Règle de décision.** Comparer les médianes de fps et de p99. Un écart ne compte que s'il dépasse max(3 %, 2 × l'écart entre runs). Le plafond de 1000 fps peut saturer le preset 640×480 jusqu'à BM-2.
- **Images de référence.**
  `+set activeAction "wait 100; screenshot_tga g100; wait 100; screenshot_tga g200; ..." +set timedemo 1 +demo bench_ffa`
  - Le timedemo avance de exactement 50 ms par frame (cl_cgame.cpp:1664-1673) et `wait` compte des frames, donc les captures tombent toujours au même instant de jeu.
  - Comparer avec `magick compare -metric AE -fuzz 3% a.tga b.tga diff.png`. Les références dépendent de la machine.
- **Chaque PR de perf** joint son tableau avant/après et ses compteurs `r_speeds 8`. Sans chiffres, pas de merge.

**Serveur**

- **Rampe :** `tools/bench/svramp.py <jk2mvded> --maps ffa_bespin,ffa_ns_streets --fps 20,40` lance le dédié (`dedicated 1`, `sv_maxclients 32`, `sv_hibernateFps 0`, `g_gametype 0`, `fraglimit 0`, `timelimit 0`, `logfile 1`), ajoute les bots par paliers de 0, 8, 16, 24 puis 31 et lit `serverstats` par rcon après 10 s de mise en place et 30 s de mesure. Il écrit un CSV par palier et dit où le p99 franchit 25 %, 50 % et 100 % du budget. Le mode d'emploi est en tête du script.
- **Pièges, tous vérifiés :**
  - les bots ne comptent pas comme joueurs, donc sans `sv_hibernateFps 0` le serveur hiberne à 4 Hz ;
  - sans `dedicated 1`, le serveur envoie des heartbeats aux masters publics ;
  - au-delà de 32 arguments `+`, les suivants sont ignorés silencieusement : passer par `+exec` ;
  - ajouter les bots sans `wait` les fait expulser pour « overflow » ;
  - rcon ne prend qu'un paquet par seconde et par adresse, après 10 d'un coup : un `addbot` par paquet toutes les 0,25 s n'a fait entrer que 16 bots sur 31 ;
  - une écriture qui attend le disque bloque la frame : avec `logfile 2` et la console écrite dans un fichier, un disque partagé très chargé a donné des frames de 7 et 11 s ;
  - une ERR_DROP sort avec le code 0, il faut donc lire le log.
- **CPU avant BM-7 :** `typeperf "\Process(jk2mvded)\% Processor Time" -si 1`, puis ms par frame = CPU% × 10 / sv_fps.
- **Les bots ne testent ni l'encodage ni le netchan.** `sv_benchBotSnapshots 1` (BM-9, par défaut dans svramp.py) ajoute l'encodage de leurs snapshots ; le netchan attend des clients headless (BM-10) avec une IP de loopback par client.
- **En CI :** soak sans assets sur BSP de 856 octets (BM-11), puis Callgrind en instructions par `SV_Frame` (BM-14), stable à environ 1 % près contre 10 à 30 % pour le temps mural.

## 6. Ce que toi seul peux faire

- Enregistrer les démos de référence avec les assets retail et lancer la baseline BM-3 **avant la première PR**, idéalement sur un portable iGPU et sur une machine avec carte dédiée.
- Générer et tenir à jour les images de référence sur ton GPU, et ne les rebaser qu'exprès. Les images llvmpipe de la CI ne jugent pas le vrai rendu.
- Trancher les questions de goût, en jouant en duel et en FFA :
  - taille et flou du glow, ambiances couleur et leurs bornes, contenu des presets ;
  - plus tard : seuil du bloom, tonemapper, intensité des dlights par pixel ;
  - vérifier que `classic` « sent » toujours le retail.
- Vérifier la compatibilité à la main à chaque phase : serveurs 1.02/1.03/1.04 réels, cgame de base, MVSDK, mods populaires. Les outils démo doivent refuser d'agir en partie live.
- Tester sur une matrice de pilotes (NVIDIA, AMD, Intel sous Windows, Mesa, macOS GL 2.1 legacy) avant que `r_fbo`, `r_vbo` ou `r_dlightMode` entrent dans un preset.
- Lancer les rampes de bots sur de vraies maps (fichiers `.wnt`) et organiser une soirée test à `sv_fps 40` avec de vrais joueurs avant de publier le preset `competitive`.
- Profiler avec Tracy (BM-15) ou WPR/WPA avant d'optimiser, pour que l'ordre suive les données plutôt que les estimations (±2x). RB-5 l'a montré : 900 lignes sans gain, quand le profil désignait les marques.
- Tourner et diffuser les vidéos : avant/après après la phase 1, « tes démos 2003 rejouées en cinématique » après les phases 2-3.
- Prendre les décisions produit :
  - garder ou abandonner le build XP ;
  - ce qui part en amont vers mvdevs ;
  - dépendances ffmpeg (processus externe) et libjpeg-turbo ;
  - plafond côté serveur des ambiances couleur ou non.

## 7. Risques et garde-fous

- **Rien n'est mesuré ici.** Tous les gains sont des estimations tirées du code et de forks comparables (Quake3e, rend2, ioq3), à ±2-3x. Garde-fous : la baseline d'abord, un seuil de bruit, et retirer toute PR qui n'atteint pas sa métrique.
- **À `com_maxfps 125`, les gains de débit sont invisibles pour beaucoup de joueurs.** Exprimer les objectifs en p99 et 1 % low, sur iGPU, en 240 Hz et à 32 joueurs. Le limiteur à ms entières par défaut reste intact, parce qu'il conditionne la physique.
- **Retirer le `glFinish` du glow** peut réveiller un vieux bug de pilote ATI. La porte `r_dynamicGlowFinish` est là pour ça.
- **Sauter la passe gamma quand la LUT est l'identité** (idée des trois brouillons) n'est pas bit-exact. Le shader échantillonne la LUT sans décalage d'un demi-texel, donc l'« identité » actuelle décale les valeurs jusqu'à environ 2 LSB aux extrêmes. Et avec `r_overBrightBits 1` par défaut, la LUT n'est presque jamais l'identité. Je ne garde donc que `CopyTexSubImage`.
- **Étalonnage et visibilité.** Il faut `r_gammamethod 2` et ARB fp : le signaler dans `gfxinfo`. Une ambiance extrême peut devenir une aide à la visibilité, donc bornes serrées et presets sobres. Un éventuel plafond serveur passerait par une configstring propre au fork, jamais par mvapi.h.
- **Les outils démo sont des wallhacks potentiels.** Chaque commande est conditionnée à `clc.demoplaying`, avec un test. `video-pipe` : cvar en `CVAR_VM_NOWRITE`, traitée comme arguments uniquement.
- **Ghoul2 est partagé avec le serveur.** Il faut les tests FE-16 sur x86 et ARM et `-ffp-contract=off` avant tout refactor. Ne pas « corriger » la garde morte `if (!boneUsedList)` des deux boucles d'unsquash (tr_ghoul2.cpp) : le test FE-16 `ClientStaleBones` casse si on le fait.
- **VQ-5 (FBO) est l'étape la plus risquée :** MSAA (résolution par blit), stéréo, `GL_FRONT`, ordre captures/AVI, macOS legacy. Le chemin par copies reste le repli `r_fbo 0`.
- **RB-4, cache d'état GL :** il peut devenir faux près du code qui contourne les wrappers (flou du glow, gamma, tr_backend.cpp:1551-1569, 1669). Invalider le cache à ces frontières.
- **Mémoire :** SV-3 fait passer l'anneau de 18,5 à 37 Mio à 32 slots (74 Mio avec `sv_snapshotEntityBudget 256`), plus FBO, VBO et SSAA (`r_renderScale 2` quadruple les cibles et les tampons de capture). C'est serré sur les builds 32 bits.
- **Mods et tick à 40 Hz :** certains mods supposent des frames de 50 ms. Tester mod par mod, en opt-in.
- **Épuisement :** les phases 1 à 3 représentent environ un an à temps partiel. Chaque phase doit se suffire à elle-même. PX-4/6/7 peuvent être avancés pour garder la motivation. Les gros paris ne démarrent que sur preuve mesurée.

## 8. Idées écartées et pourquoi

- **Thread de rendu (RB-13)** : XL, risque de courses avec Ghoul2 et les requêtes cgame. ioq3 a abandonné le SMP. Mieux vaut le threading des pilotes (glthread) une fois RB-5 fait.
- **Matériaux type rend2 dans le renderer GL1 (VQ-17)** : il n'y a ni normal maps ni deluxemaps dans JK2. Le port de rd-rend2 a été étudié et écarté, voir la phase 5.
- **FOV Hor+ côté moteur (PX-3)** : le FOV appartient au cgame, avec un risque d'avantage compétitif. MVSDK a déjà `cg_fovAspectAdjust`.
- **Relever `MAX_CLIENTS`, `MAX_GENTITIES` ou la limite de 256 entités par snapshot** : c'est du protocole ou de l'ABI des VM, donc interdit par la contrainte de compatibilité.
- **Paralléliser la simulation du jeu** : syscalls VM synchrones et CM global. Seule la phase snapshots (SV-8) est parallélisable, et son gain reste inconnu tant que BM-7 n'a pas mesuré.
- **JIT QVM Quake3e (SV-10), relais MVTV (SV-12), skinning GPU (FE-8), pool de threads Ghoul2 (FE-6), évaluation paresseuse des points d'attache (FE-7)** : chacun L ou XL. Ce sont des spikes go/no-go à lancer seulement si un profil montre que leur cible pèse au moins 20 % du temps de frame.
- **SSAO (VQ-13), shadow maps joueurs sous l'éclairage fixe (VQ-16 ; celles des sabres et des tirs existent, voir la phase 5)** : coût CPU (double skinning), équité (ombres visibles derrière les coins), peu de « wow » par heure investie.
- **Fusion d'étapes sur 4 TMU (RB-10)** : écart d'environ 1 LSB, gain incertain. On regarde seulement si `r_speeds 8` montre beaucoup de shaders à 3 étapes ou plus.
- **API temps sub-ms (PX-23) et navigateur 2.0 (PX-24)** : demandent des changements dans mvsdk, coordination amont nécessaire.
- **Discord Rich Presence (PX-19)** : dépendance tierce et question de vie privée, plus tard et opt-in.
- **Skip de la passe gamma quand la LUT est l'identité** : pas bit-exact et rarement applicable (voir §7).
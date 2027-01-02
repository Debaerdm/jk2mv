.. Keep this file in sync with wiki entries

======================
New and Modified Cvars
======================

:Name: com_busyWait
:Values: "0", "1"
:Default: "0"
:Description:
   Enable / Disable old "busy" game loop using 100% CPU time.

..

:Name: com_debugMessage
:Values: "0", "1"
:Default: "0"
:Description:
   Print warnings about field overflows in network messages. Useful
   for debugging modules.

..

:Name: com_speeds
:Values: "0", "1", "3"
:Default: "0"
:Description:
   Print the time spent in each part of every frame, in milliseconds with
   microsecond resolution: all, server (sv), events (ev), client (cl), game
   module (gm), renderer frontend (rf) and backend (bk).
   | 3: Also print the time spent processing each server packet.

..

:Name: com_timestamps
:Values: "0", "1"
:Default: "1"
:Description:
   Print timestamps in qconsole.log and system console.

..

:Name: fs_forcegame
:Values: Foldername
:Default: "" (Not set)
:Description:
   Overrides the active folder, allowing a server/client to store configs and
   other data in a specific folder independent of the active mod (``fs_game``).
   All new configs, screenshots, demos, etc. stored by the game end up in the
   specified folder. This folder may also be "base".

   Load order:

   | ``base``
   | ``fs_basegame cvar``
   | ``fs_game cvar``
   | ``fs_forcegame cvar``

..

:Name: fs_assetspathjka
:Values: Foldername
:Default: "" (Not set on portable); autodetected for non-portable
:Description:
   Sets the path to load JKA assets from.

..

:Name: fs_basejka
:Values: Foldername
:Default: "basejka" (if fs_assetspathjka is empty); "base" (if fs_assetspathjka is set)
:Description:
   Name of the folder containing the JKA assets within fs_assetspathjka. If
   fs_assetspathjka is not set the game tries to load assets from the specified
   folder in fs_basepath and fs_homepath.

..

:Name: fs_loadjka
:Values: "0", "1"
:Default: "1"
:Description:
   Enables loading of JKA assets when fs_assetspathjka point to a valid JKA
   folder.

-----------
Client-Side
-----------

:Name: cl_autoDemo
:Values: "0", "1"
:Default: "0"
:Description:
   When enabled, starts recording a demo automatically on joining a
   server. Current and single last demo are stored
   in ``demos/LastDemo`` directory.

..

:Name: cl_autoDemoFormat
:Values: Format String
:Default: "%t_%m"
:Description:
   Filename format for demos saved with ``saveDemo`` command. Valid
   format tokens are:

   | %d: local date
   | %m: map
   | %n: custom name supplied as an argument to ``saveDemo`` command
   | %p: player name
   | %t: sequence of server timestamps when ``saveDemo`` was executed
   | %%: % character

..

:Name: cl_aviFrameRate
:Values: Integer from 1 to 1000
:Default: "30"
:Description:
   Frame rate for recording with ``video`` command.

..

:Name: cl_aviMotionJpeg
:Values: "0", "1"
:Default: "1"
:Description:
   Record AVI using Motion JPEG video compression format. Much smaller
   file size for little quality loss.

..

:Name: cl_aviMotionJpegQuality
:Values: Integer from 0 to 100
:Default: "90"
:Description:
   JPEG quality used by AVI Motion JPEG compression. Lower values result
   in worse quality and smaller file size.

..

:Name: cl_drawRecording
:Values: "0", "1", "2"
:Default: "1"
:Description:
   | 0: don't draw any demo recording indicator
   | 1: draw filename and demo size near the top of the screen
   | 2: draw red dot in the bottom left corner

..

:Name: cl_demoTimeline
:Values: "0", "1"
:Default: "0"
:Description:
   During demo playback, show the playback speed, the elapsed time, the
   progress through the demo file and the camera mode at the bottom of the
   screen.

..

:Name: cl_freecamSpeed
:Values: Float
:Default: "400"
:Description:
   Speed of the demo free camera (``demo_freecam``), in units per second.

..

:Name: cl_demoHideHud
:Values: "0", "1"
:Default: "0"
:Description:
   Hide the HUD, scoreboard, chat and console notify lines during demo
   playback, for clean shots and videos. Has no effect in a live game.

..

:Name: cl_fovAspectFix
:Values: "0", "1"
:Default: "0"
:Description:
   Widescreen field of view. Mods based on the original code keep the
   horizontal fov on any screen, so 16:9 and 21:9 screens see less at the
   top and bottom than 4:3. With 1, ``cg_fov`` counts as a 4:3 value and
   wide screens see the same height plus more on the sides ("Hor+"), zoom
   scopes included. It does nothing on screens up to 4:3 or when the server
   fixes the fov (dmflags 16).

   | 0: the fov is left to the mod: the original view, unless you turned on
     the mod's own ``cg_fovAspectAdjust``.
   | 1, with a mod that has ``cg_fovAspectAdjust`` (MVSDK mods, including
     jk2mv's own base modules): the mod widens the view as with
     ``cg_fovAspectAdjust 1`` and places the dynamic crosshair, the rocket
     lock box and the saber clash flares for that wider view.
     ``cg_fovAspectAdjust`` and the config keep your own value. This
     assumes the mod reads its ``cg_fovAspectAdjust`` as MVSDK does, through
     the cvar it registered.
   | 1, with other mods (the original 1.02 to 1.04 modules, also used on pure
     servers without jk2mv's modules): the engine widens the view, whatever
     ``cg_fovAspectAdjust`` holds. What the mod draws over points of the
     world away from the screen center (dynamic crosshair, rocket lock box,
     saber clash flares) then drifts off target; with
     ``cg_dynamicCrosshair 0`` the crosshair stays fixed in the center.

..

:Name: cl_perfOverlay
:Values: "0", "1", "2"
:Default: "0"
:Description:
   | 1: show the frame rate, the 1% low frame rate and the frame time in
     the top right corner
   | 2: also draw a frame time graph (green under 16.7 ms, yellow under
     33.3 ms, red above)

..

:Name: cl_preset
:Values: "classic", "enhanced", "ultra", "competitive", "movie", "custom"
:Default: Read only
:Description:
   The preset (see ``preset``) whose values the visual cvars have, or
   "custom" when they match none of them. The Graphics Preset row of
   Setup > Video shows it.

..

:Name: con_height
:Values: Decimal > 0
:Default: "0.5"
:Description:
   Fraction of a screen which should be occupied by in-game console.

..

:Name: con_scale
:Values: Decimal > 0
:Default: "1"
:Description:
   Scale console font relative to it's original size.

..

:Name: con_timestamps
:Values: "0", "1"
:Default: "0"
:Description:
   Draw local timestamps in console and condump output.

..

:Name: in_mouse
:Values: "0", "1", "2", "3"
:Default: "1"
:Description:
   Mouse input mode

   | 0: Mouse disabled.
   | 1: Same as in retail client - high latency, follows desktop mouse speed and acceleration settings.
   | 2: Raw, no acceleration, lowest latency.
   | 3: Raw, lowest latency but with desktop mouse speed and acceleration settings.

..

:Name: mv_allowDownload
:Values: "0", "1"
:Default: "1"
:Description:
   Enable / Disable Downloads. If you turn this off, the download
   popup will not appear and you will not be asked wether a file
   should be downloaded.

..

:Name: mv_apienabled
:Values: "0", "1", "2", "3"
:Default: Max supported MVAPI level
:Description:
   Max MVAPI level modules can use. 0 disables MVAPI SysCalls
   completely.

..

:Name: mv_consoleShiftRequirement
:Values: "0", "1", 2
:Default: "1"
:Description:
   | 0: shift is not required to open/close the console.
   | 1: shift is required to open the console but not to close it.
   | 2: shift is required to both, open and to close the console.

..

:Name: mv_nameShadows
:Values: "0", "1", 2
:Default: "2"
:Description:
   | 0: no name shadows at all.
   | 1: name shadows enabled on every version.
   | 2: name shadows enabled in 1.02 mode.

..

:Name: mv_menuOverride
:Values: "0", "1"
:Default: "0"
:Description:
   Allow loading custom UI modules in the main menu. Beware! This
   gives full control over downloaded content to the mod, there will
   be no download popup. Use only for testing.

..

:Name: mv_slowrefresh
:Values: Integer >= 0
:Default: "3"
:Description:
   Number of requests on a serverlist refresh sent per second to
   servers in the list. Some providers filter packets on a high number
   of requests to a lot of different IP addresses in a short
   time. (e.g. two major ISPs in Germany: "Kabel Deutschland", "Kabel
   BW").

..

:Name: r_consoleFont
:Values: "0", "1", "2"
:Default: "1"
:Description:
   Font used in console, timer, message input field and other places:

   | 0: Original charsgrid_med
   | 1: Code New Roman
   | 2: M+ 1M

..

:Name: r_dynamicGlow
:Values: "0", "1", "2"
:Default: "0"
:Description:
   Enable / Disable dynamic glow effect.
   | 2: Debug view, shows only the glow buffer.

..

:Name: r_dynamicGlowPasses
:Values: Integer >= 1
:Default: "5"
:Description:
   Number of blur passes applied to the glow.

..

:Name: r_dynamicGlowDelta
:Values: Float
:Default: "0.8"
:Description:
   Distance between the blur samples of each pass.

..

:Name: r_dynamicGlowIntensity
:Values: Float
:Default: "1.13"
:Description:
   Brightness of the glow.

..

:Name: r_dynamicGlowSoft
:Values: "0", "1"
:Default: "1"
:Description:
   Use soft blending for the glow.

..

:Name: r_dynamicGlowWidth / r_dynamicGlowHeight
:Values: Integer
:Default: "320" / "240"
:Description:
   Resolution of the glow buffer. Requires vid_restart.

   | 0: automatic, about a quarter of the screen resolution, with more blur
     passes at high resolutions so glows look the same size but stay sharp.

..

:Name: r_dynamicGlowFinish
:Values: "0", "1"
:Default: "0"
:Description:
   Wait for the GPU in the middle of the glow pass, as older versions always
   did. Only useful as a workaround for drivers that draw glows incorrectly.

..

:Name: r_colorGrade
:Values: "", "cinematic", "vivid", "cold", "warm", "noir"
:Default: "" (Not set)
:Description:
   Color mood applied by the post-process gamma pass (``r_gammamethod 2``) at
   no runtime cost. ``r_saturation``, ``r_contrast`` and ``r_vibrance``
   adjust it further, or work on their own. With ``r_fbo 1`` it is applied
   to the 3D view only, so the HUD, menus and console keep their colors.

..

:Name: r_colorGradeSplit
:Values: "0", "1"
:Default: "0"
:Description:
   Before/after comparison of the color settings: the left half of the screen
   keeps the original colors. With ``r_fbo 1`` the 3D view is split, and
   only it shows the divider.

..

:Name: r_contrast / r_saturation / r_vibrance
:Values: Float (0.5 - 1.5 / 0.0 - 2.0 / -1.0 - 1.0)
:Default: "1" / "1" / "0"
:Description:
   Contrast, saturation and vibrance (a saturation boost that spares already
   vivid colors) of the post-process color grading, see ``r_colorGrade``.

..

:Name: r_maxFrameLatency
:Values: "0" - "3"
:Default: "0"
:Description:
   How many frames the CPU may prepare ahead of the GPU. Drivers usually
   queue up to 3, which adds input lag. 1 waits each frame until the GPU is
   done (lowest lag, can cost frame rate), 2 lets one frame overlap.
   | 0: left to the driver.
   Needs OpenGL 3.2 or ARB_sync.

..

:Name: r_gpuTimers
:Values: "0", "1"
:Default: "0"
:Description:
   Measure the GPU time of each frame, and of the dynamic glow, the
   post-process passes (gamma, ``r_fbo`` effects) and the shadow maps
   (``r_dlightShadows``), with GL timestamps read a few frames later so
   nothing waits for the GPU. ``cl_perfOverlay`` shows them and ``benchmark``
   adds GPU time percentiles and a gpu_usec column. Needs OpenGL 3.3 or
   ARB_timer_query.

..

:Name: r_dlightPriority
:Values: "0", "1"
:Default: "0"
:Description:
   Surfaces can take 32 dynamic lights per scene. With more (big fights:
   sabers, shots, explosions), 0 keeps the first 32 added, whatever they
   are; 1 collects up to 256 and keeps the 32 that matter most for the view:
   lights entirely behind the viewer are dropped (not when the scene has a
   mirror or portal entity, as on duel_hangar, even out of sight), the
   others rank by brightness and distance to the viewer or to a portal's
   camera. A light kept in the previous frame stays until another one
   matters clearly more, or until it is 1.5 times its radius behind the
   viewer, so the choice doesn't flicker.
   No difference with 32 lights or fewer. The enhanced, ultra, competitive
   and movie presets set 1.

..

:Name: r_dlightMode
:Values: "0", "1", "2"
:Default: "0"
:Description:
   | 0: classic dynamic lights (saber, blaster and explosion lights), projected
     along the vertical axis, which smears them on walls and shows the
     triangles of large surfaces.
   | 1: per-pixel dynamic lights: round, smooth spots of about the classic
     size, shaded by the surface direction (both sides of two-sided
     surfaces, like grass, face the light). Needs ARB vertex and fragment
     programs, otherwise the classic lights are used. ``r_dlightBacks 0``
     leaves the sides facing away from the light dark.
   | 2: lights that fill the room: a saber shines from its whole blade and
     reaches the walls around it, players are lit per pixel too, and surfaces
     get relief and reflections made from their texture. The lights that
     matter most cast shadows (``r_dlightShadows``); the others can show on
     the other side of a thin wall. Set by the ``ultra`` and ``movie``
     presets. Needs OpenGL 2.1, otherwise 1 is used.

..

:Name: r_dlightShadows
:Values: "0" - "8"
:Default: "4"
:Description:
   With ``r_dlightMode 2``, how many lights cast shadows at once: those that
   fill most of the view, sabers first of all. Walls, doors and players stop
   their light, your own body too in the first person view; grates and leaves
   let it through their holes. A shadow is sharp where it starts and gets
   softer away from there. In a big fight each light takes some time from the
   CPU and the graphics card. 0: no shadows, 8 in the ``movie`` preset. Needs
   framebuffer objects, otherwise the lights cast none.

..

:Name: r_dlightReach
:Values: "1" - "10"
:Default: "3"
:Description:
   With ``r_dlightMode 2``, how many times farther than the classic light a
   saber reaches. The lights of shots and explosions, large already, grow a
   quarter as much.

..

:Name: r_dlightIntensity
:Values: "0" - "8"
:Default: "1"
:Description:
   Brightness of the lights of ``r_dlightMode 2``.

..

:Name: r_dlightRelief
:Values: "0" - "4"
:Default: "1"
:Description:
   Relief and reflections that the lights of ``r_dlightMode 2`` give to
   surfaces. 0: smooth, matte surfaces.

..

:Name: r_fbo
:Values: "0", "1"
:Default: "0"
:Description:
   Render each frame into an offscreen buffer (framebuffer object) and show
   it through the post-process gamma pass. On its own it looks the same as 0,
   and the dynamic glow gets faster (no screen copies, finer blur);
   ``r_hdr``, ``r_bloom`` and ``r_renderScale`` need it. Requires
   ``r_gammamethod 2`` and vid_restart. With MSAA the offscreen buffer is
   multisampled. ``r_measureOverdraw`` is turned off with it.

..

:Name: r_hdr
:Values: "0", "1"
:Default: "0"
:Description:
   With ``r_fbo``, render the 3D view in 16-bit floating point, so additive
   light (sabers, blaster bolts, explosions, lights) keeps adding up past
   full brightness. At the end of the view the highlights roll off smoothly
   towards white instead of clipping; the HUD and menus are not affected.
   Requires vid_restart.

..

:Name: r_exposure
:Values: Float (0.25 - 4.0)
:Default: "1"
:Description:
   Brightness of the 3D view before the highlight roll-off of ``r_hdr``.

..

:Name: r_bloom
:Values: "0", "1", "2"
:Default: "0"
:Description:
   With ``r_fbo``, bright parts of the 3D view glow softly into their
   surroundings; with ``r_hdr`` the glow keeps their color. Requires
   vid_restart.

   | 2: debugging, blooms the whole frame including the HUD, at threshold 0.

..

:Name: r_bloomIntensity / r_bloomThreshold
:Values: Float (0.0 - 4.0 / 0.0 - 1.0)
:Default: "0.5" / "0.75"
:Description:
   Strength of the bloom, and the brightness (as a fraction of white) above
   which parts of the view bloom.

..

:Name: r_motionBlur
:Values: "0", "1"
:Default: "0"
:Description:
   With ``r_fbo``, motion blur: each frame's 3D view is blended with the
   previous ones, so sabers, moving things and camera turns leave a trail
   that fades out over ``r_motionBlurTime``. The trail lasts as long at any
   frame rate and in slow motion: at 60 fps it shows as a few separate
   images, at 250 fps as a smooth smear. The HUD, menus and console stay
   sharp; bloom and ``r_hdr`` apply to the blurred view, and screenshots and
   videos show it, except videos with ``cl_aviMotionBlur``, which blend
   frames of their own instead. Takes effect at once, and costs nothing when
   off. The movie preset sets 1.

..

:Name: r_motionBlurTime
:Values: Float (1 - 100)
:Default: "12"
:Description:
   Length of the ``r_motionBlur`` trails, in milliseconds of game time: an
   image keeps about a third of its share of the view after this time, and
   less than 5% after three times it.

..

:Name: r_renderScale
:Values: Float (0.5 - 2.0)
:Default: "1"
:Description:
   With ``r_fbo``, draw each frame, HUD, menus and console included, at the
   window size times this scale, then scale it to the window. 2 renders four
   times the pixels and averages them (supersampling): much less shimmering
   of edges and textures, even where MSAA can't help. Below 1 the frame is
   drawn smaller and stretched, a bit blurry but lighter for slow GPUs.
   Text, bloom and the performance overlay keep their size on the screen.
   Screenshots and videos have the render size: at 2, four times the
   pixels, memory and disk space (see ``r_screenshotWindowSize``). The scale
   is lowered if the GPU can't render that large, and set back to 1 if the
   render targets can't be made; 0 or less is the same as 1. Requires
   vid_restart.

..

:Name: r_screenshotWindowSize
:Values: "0", "1"
:Default: "0"
:Description:
   With ``r_renderScale``, 1 takes screenshots at the window's size, as the
   frame is shown in it, instead of at the render size. Videos keep the
   render size.

..

:Name: r_captureAsync
:Values: "0", "1"
:Default: "1"
:Description:
   1 reads screenshots and the frames of ``video`` and ``video_mp4`` back in
   the background (pixel buffer objects, OpenGL 2.1), so the game no longer
   waits for the graphics card to finish each captured frame, and encodes
   the MJPEG frames of ``video`` (``cl_aviMotionJpeg 1``) on up to 4 threads
   (one less than the CPU cores) while the next ones are drawn: such a
   recording runs up to 4 times faster. The files get the same images, a
   little later: a screenshot a frame or two later, a video frame a few
   video frames later. 0 reads and encodes them at once, as before; so does
   a graphics card without pixel buffer objects. ``gfxinfo`` tells which way
   is used.

..

:Name: r_environmentMapping
:Values: "0", "1"
:Default: "1"
:Description:
   Disable environment mapping for better performance on low-end
   machines.

..

:Name: r_ext_multisample
:Values: "0", "2", "4", "8", "16"
:Default: "0"
:Description:
   Multisample anti-aliasing. May not work on all machines.

..

:Name: r_ext_alphaToCoverage
:Values: "0", "1"
:Default: "0"
:Description:
   With multisampling (``r_ext_multisample``), antialias the cut-out edges of
   foliage, fences and grates using alpha to coverage. Their textures get a
   copy with sharpened alpha, so leaves and bars stay solid at any distance
   and only their edges are smoothed. Takes effect at the next vid_restart
   or map load.

..

:Name: r_ext_texture_filter_anisotropic
:Values: "0", "2", "4", "8", "16"
:Default: "2"
:Description:
   Anisotropic filtering level. Higher values increase image quality
   with little performance loss.

..

:Name: r_fontSharpness
:Values: Decimal >= 0
:Default: "1"
:Description:
   Relative font sharpness (doesn't affect console font).

   | 0: Always use original low-res fonts
   | 1: Best quality (in fau's opinion)

..

:Name: r_gammamethod
:Values: "0", "1", "2"
:Default: "2"
:Description:
   Method for applying gamma correction. Keep in mind that using
   non-functional gamma method disables not only ``r_gamma``, but also
   ``r_overbrightbits``.

   | 0: Pre-processing. Causes washed out colors. Use as last resort.
   | 1: Hardware gamma. Works only in fullscreen.
   | 2: Post-processing. Works in both fullscreen and windowed.

..

:Name: r_highdpi
:Values: "0", "1"
:Default: "1"
:Description:
   Enable / Disable high DPI rendering when desktop scaling is
   enabled.

..

:Name: r_openglMipMaps
:Values: "0", "1"
:Default: "1"
:Description:
   Enable / Disable OpenGL mipmap generation. Disable to restore
   original downsampling algorithms.

..

:Name: r_saberGlow
:Values: "0", "1"
:Default: "1"
:Description:
   Enable / Disable dynamic glow on saber shaders. Turn off
   if it breaks your custom saber model.

..

:Name: r_textureLODBias
:Values: Decimal
:Default: "0"
:Description:
   Adjust OpenGL texture Level of Detail bias. Useful for some low
   quality video drivers. Small negative values (eg "-0.2") can help
   with distant textures appearing blurry.

..

:Name: s_muteWhenMinimized
:Values: "0", "1"
:Default: "1"
:Description:
   Mute all sounds when client window is minimized.

..

:Name: s_muteWhenUnfocused
:Values: "0", "1"
:Default: "1"
:Description:
   Mute all sounds when client window is unfocused.

..

:Name: r_printMissingModels
:Values: "0", "1"
:Default: "0"
:Description:
   Print a warning when a model fails to load.

..

:Name: con_opacity
:Values: 1 >= Decimal >= 0
:Description:
   Opacity of the in-game console.

..

:Name: con_skipNotifyKeyword
:Values: String
:Default: "" (Not set)
:Description:
   Keyword used by modules to print messags into the console that
   should not appear as notifications. JKA uses the builtin keyword
   ``[skipnotify]`` and some mods seem to have adopted this. To increase
   compatibility with those mods this cvar can be used.

-----------
Server-Side
-----------

:Name: mv_apiConnectionless
:Valid: "0", "1"
:Default: "1"
:Description:
   Controls if game module may use MVAPI 1 to receive and send
   connectionless packets with arbitrary source and destination. When
   disabled SysCalls always return qtrue as if error occured.

..

:Name: mv_serverversion
:Valid: "auto", "1.04", "1.03", "1.02"
:Default: "1.04"
:Description:
   Decides which gameversion the server will run on. "auto" will host
   a 1.04 server if assets5.pk3 is found, 1.03 if assets2.pk3
   is available and if only assets0.pk3 and assets1.pk3 can be found
   it will host a 1.02 server. *Make sure you have only mods
   compatible with the hosted gameversion in your base/mod directory.
   The dedicated server expects you to know what you are doing.*

..

:Name: mv_httpdownloads
:Valid: "0", "1"
:Default: "0"
:Description:
   Switches http downloads on and off.

..

:Name: mv_httpserverport
:Valid: 0-65535 (TCP Port), Any URL (http://...)
:Default: "0"
:Description:
   If a number is provided it decides on which TCP port the builtin
   HTTP-Server will listen on. If set to zero it will automatically
   choose a port between 18200 and 18215, trying every single one till
   it finds an unused port. Make sure that this port is opened in your
   Firewall / NAT. Since JK2MV 1.1 external HTTP Servers are
   supported. The URL should point to the GameData directory of your
   file server. Note that clients also need at least JK2MV 1.1 in case
   you are using a URL. Older JK2MV versions will not detect the
   availability of HTTP Downloads in this case.

..

:Name: mv_fixnamecrash
:Valid: "0", "1"
:Default: "1"
:Description:
   Blocks the use of chars from the extended ASCII table which can
   cause a crash if used correctly.

..

:Name: mv_fixforcecrash
:Valid: "0", "1"
:Default: "1"
:Description:
   Blocks the use of malformed forceconfig strings which can cause a
   crash if used correctly.

..

:Name: mv_fixgalaking
:Valid: "0", "1"
:Default: "1"
:Description:
   Blocks the use of "galak_mech" as a playermodel on the serverside
   so legacy clients will not crash. Only useful in 1.02 mode.

..

:Name: mv_fixbrokenmodels
:Valid: "0", "1"
:Default: "1"
:Description:
   Blocks the use of "kyle/fpls" and "morgan" as a playermodel. These
   models have invisible parts and thus are some kind of ghosting.
   Only useful in 1.02 mode.

..

:Name: mv_fixturretcrash
:Valid: "0", "1"
:Default: "1"
:Description:
   Removes all blaster missiles from the game before hitting the
   engine limit to prevent players from crashing a server with the
   turret/sentry.

..

:Name: mv_blockchargejump
:Valid: "0", "1"
:Default: "1"
:Description:
   Blocks a hack which can be used to jump higher then normally
   possible.

..

:Name: mv_blockspeedhack
:Valid: "0", "1"
:Default: "1"
:Description:
   Blocks the speedhack which can be used to run faster.

..

:Name: mv_fixsaberstealing
:Valid: "0", "1"
:Default: "1"
:Description:
   Prevents spectators from stealing saber.

..

:Name: mv_fixplayerghosting
:Valid: "0", "1"
:Default: "1"
:Description:
   Prevents "player ghosting" bug, where players can freely walk
   through affected player.

..

:Name: mv_resetServerTime
:Valid: "0", "1", "2"
:Default: "1"
:Description:
   Reset internal server time on map restart. Helps to avoid high
   server time bugs. Breaks queue in duel gametype on basejk. May
   cause issues with other mods.

   | 0: Never (compatible)
   | 1: Always except in Duel gametype
   | 2: Always

..

:Name: sv_autoRecord
:Values: "0", "1", "2"
:Default: "0"
:Description:
   Records a server-side demo (see ``svrecord``) of every player from their
   first snapshot in the game, a new one on each map, until they leave, the
   map changes or ``svstoprecord`` stops it. The files are
   demos/<date>-<time>_<map>_<client number>_<player name>.dm_16 (.dm_15 on
   1.02 and 1.03 servers). Nothing is ever deleted: a recorded player takes
   about 1.5 KB/s of disk in a quiet game and up to 15 KB/s in a 25-player
   fight at sv_fps 40 (100 KB to 1 MB per minute), so clean the folder up
   regularly.

   | 0: Off.
   | 1: Players.
   | 2: Players and bots.

..

:Name: sv_autoWhitelist
:Values: "0", "1"
:Default: "1"
:Description:
   Automatically add IPs of players to a whitelist. Whitelisted IPs
   are can still access the server while it's under a DOS attack and
   they are stored in ipwhitelist.dat file. Collecting IP addresses
   without consent may be against European Union's General Data
   Protection Regulation.

..

:Name: sv_benchBotSnapshots
:Values: "0", "1"
:Default: "0"
:Description:
   For load tests with bots. Bots get no network messages (the game module
   reads their snapshots directly), so a server full of bots skips the
   encoding of the snapshots (entity deltas and Huffman compression), the
   main cost of each human client. With 1, the snapshot built for each bot
   is also encoded into the message a human client would get, counted in
   ``serverstats`` and ``sv_statsLog`` like the snapshots sent to clients
   (``serverstats`` says so), then dropped: nothing is sent and the bots
   play the same. A bot gets as many of them as a client with its "snaps"
   setting would, through ``sv_minSnaps``, ``sv_maxSnaps`` and
   ``sv_enforceSnaps`` (20 a second for the bots of the base game,
   ``sv_fps`` with ``sv_enforceSnaps 1``), but the rate never holds one
   back. Each is delta compressed against the previous one, as for a client
   that acknowledges each snapshot before the next is sent: a client with a
   high ping or lost packets gets somewhat larger deltas. Sending them
   (netchan, packets) is not included. Not saved in the configuration.
   ``tools/bench/svramp.py`` runs a whole bot ramp with it.

..

:Name: sv_enforceSnaps
:Values: "0", "1"
:Default: "0"
:Description:
   Ignore the client preference for "snaps" and try to send a snapshot per
   server frame (sv_fps) if sv_maxSnaps and the client rate permit it.

..

:Name: sv_fastFragments
:Values: "0", "1"
:Default: "1"
:Description:
   A message of 1300 bytes or more leaves in fragments of up to 1300 bytes:
   the gamestate a client gets when it connects and at each map change, a
   big snapshot (many players in view, ``cl_nodelta``, a client that lost
   its delta base), download blocks. With 1, the server sends each fragment
   as soon as the client's rate allows, between server frames too, and the
   next snapshot once the rate has given the last fragment its time. With
   0, it sends one fragment per server frame at most, and the second
   fragment of a gamestate up to a second after the first, as 1.04 servers
   do. The packets are the same either way, so every client puts them
   together, and a message under 1300 bytes leaves as before. With 31 bots
   on ffa_bespin at sv_fps 20, the gamestate (7.6 KB in 6 fragments) took
   75 ms instead of 1.2 s at rate 90000 and 270 ms instead of 1.4 s at rate
   25000, and a client at rate 90000 that gets 2 KB snapshots got 20 a
   second instead of 10. ``tests/net/netchan_timing.py`` measures it.

..

:Name: sv_floodProtect
:Values: Integer >= 0
:Default: "3"
:Description:
   | 0: Disable flood protection.
   | 1: Original flood protection - 1 client command per second.
   | 2+: Relaxed flood protection - Allow sv_floodProtect commands
     at once (burst), after this 1 command per second (rate).

..

:Name: sv_fps
:Valid: 1-1000
:Default: "20"
:Description:
   Server frames per second: the game runs every 1000 / sv_fps ms, and a
   client gets at most one snapshot per server frame. Values above 1000
   count as 1000 (they used to hang the server).

   A 40 Hz server, for competitive play, runs the game and can send
   snapshots every 25 ms instead of 50: hits, movement and what players see
   of each other are updated twice as often. Set:

   | ``sv_fps 40``
   | ``sv_maxSnaps 40``: the default, 30, caps the snapshots at 30 a second.
   | ``sv_enforceSnaps 1``: every client gets 40 snapshots a second,
     whatever its own "snaps" (jk2mv clients ask for 30).
   | ``sv_minRate 50000``: a client gets fewer snapshots when 40 x (message
     size + 48 bytes) is more than its "rate", and the menus of the
     original game offer 4000, 5000 and 25000; 50000 fits messages of up to
     1.2 KB, more than twice the average snapshot measured below.

   The cost, measured with ``tools/bench/svramp.py`` on a desktop PC (16
   threads) shared with other work, with 31 bots and
   ``sv_benchBotSnapshots 1`` on ffa_bespin and ffa_ns_streets: a frame
   takes about as long at 40 Hz as at 20 Hz (a median of 7.1 to 7.7 ms
   against 7.1 to 8.0 ms), so the server is busy twice as much, 28 to 31 %
   of one CPU core instead of 14 to 16 %. The slowest frames (99th
   percentile) take 8.6 to 9.3 ms, 34 to 37 % of the 25 ms a frame has,
   against 8.9 to 10.4 ms, 18 to 21 % of 50 ms, at 20 Hz, and no frame
   runs late; while the other work kept the machine 90 % busy, it was
   14.5 ms and 8 frames out of 1200 ran late. Each client receives 14 to
   18 KB of snapshots a second (40 of 370 to 460 bytes) instead of 9.3 to
   9.5 KB (20 of 480 to 490 bytes), plus the packet headers. Bots think and
   move in every server frame, so their cost doubles at 40 Hz; human
   players move with the commands they send, whatever sv_fps, so a server
   of players pays less than this for 40 Hz. Mods may count time in 50 ms
   server frames: try a mod at 40 Hz before using it there.

..

:Name: sv_hibernateFps
:Values: Integer >= 0
:Default: "4"
:Description:
   The fps to use while the server is in hibernation mode, in which it uses
   less CPU power. The server hibernates when no human player is connected
   (bots do not count), at the earliest 10 seconds after a map load.
   The value zero disables hibernation mode. Set it to 0 for load tests with
   bots.

..

:Name: sv_maxOOBRate
:Valid: 1-1000
:Default: "20"
:Description:
   Max out-of-bound requests handled per second. Increasing rate
   improves server responsiveness at the cost of higher CPU usage.

..

:Name: sv_maxRate
:Valid: "0", Integer >= 1000
:Default: "90000"
:Description:
   Maximum rate for each client. The client rate limits the maximum amount of
   snapshots sent to a client.

..

:Name: sv_maxSnaps
:Valid: Integer > 0
:Default: "30"
:Description:
   Maximum amount of snapshots each client should receive. This can also be
   limited by the client rate.

..

:Name: sv_maxUsercmdRate
:Valid: "0", Integer >= 500
:Default: "0"
:Description:
   Maximum number of usercmds (the movement commands a client sends, one per
   frame) the server runs per second for each client. Each one runs the
   player's movement in the game module, and a client can send up to 1000 a
   second, or many more with forged times, taking as much CPU as many
   players. A client may run half a second's worth of usercmds
   (``sv_maxUsercmdRate`` / 2) over the limit (network jitter, hitches)
   before it applies. Above it, the server runs the newest usercmds
   of each packet and drops the older ones: the player moves over the dropped
   time in one step, so it stays in sync and loses no time, but the inputs of
   the dropped usercmds are lost and its movement, whose physics depend on the
   frame rate, runs at the capped rate. Values from 1 to 499 count as 500,
   which leaves room above players at 125 to 333 fps. Bots and the local
   player of a listen server are never capped. ``clientstats`` shows the
   usercmds the server runs for each client and the ones it drops
   (received = run + dropped).

   | 0: no limit

..

:Name: sv_minRate
:Valid: Integer >= 1000
:Default: "1000"
:Description:
   Minimum rate for each client. The client rate limits the maximum amount of
   snapshots sent to a client.

..

:Name: sv_minSnaps
:Valid: Integer > 0
:Default: "1"
:Description:
   Minimum amount of snapshots each client should receive. This can also be
   limited by the client rate.

..

:Name: sv_pingFix
:Values: "0", "1"
:Default: "1"
:Description:
   Enable more accurate and bug-free ping calculation.

..

:Name: sv_statsLog
:Values: "0", "1"
:Default: "0"
:Description:
   Appends a line per second to svstats.csv in fs_homepath, with the
   statistics of the server frames of that second (see ``serverstats``): the
   wall time it covers, sv_fps, humans and bots, the frames, game frames,
   catch-up frames (several game frames at once because the server fell
   behind) and the most game frames in one, the frames that took longer than
   a game frame (1000 / sv_fps ms), the frames paced at sv_hibernateFps (they
   run several game frames on purpose, and the three counts before leave them
   aside), the packets received, the snapshots sent with their size in bytes
   (the snapshot data alone, without the reliable commands and download data
   sent with it) and their entities, the full ones (not delta compressed) and
   those of them sent because the client's delta base was gone, then the
   average and the longest time in microseconds of each stage. The first line
   of a new file names the columns. The file grows by about 10 MB a day.
   It has no column naming the server: servers that log should each have
   their own fs_homepath, as for qconsole.log.

..

:Name: sv_dynamicSnapshots
:Values: "0", "1"
:Default: "1"
:Description:
   Try to send partial snapshots if a snapshot message would otherwise overflow.
   This should help to avoid clients from dropping due to
   ``CL_ParseServerMessage: read past end of server message`` when maps or mods
   cause a lot of commands to be sent to a client in a short interval on a busy
   server.

..

:Name: sv_snapshotEntityBudget
:Valid: 64-1024
:Default: "128"
:Description:
   Size of the ring that keeps the entities of recent snapshots, so that a
   client can be sent only what changed since the last snapshot it received.
   While snapshots average no more entities than this value, the ring keeps
   the last 32 snapshots of every client slot, all a client may delta from,
   even when every slot builds a snapshot each server frame as bots do. A
   client whose last received snapshot has left the ring gets a full
   snapshot instead, several times larger, and that happens when the server
   is busiest: big fights, many bots, high ``sv_fps``. With 31 bots on
   ffa_bespin at ``sv_fps`` 40, 64 (the ring of earlier versions on a
   dedicated server with 8, 16 or 32 slots) kept at
   worst the last 0.6 s of snapshots and 128 kept 1.4 s, the most a client
   at 20 snapshots per second can delta from. A listen server gets the same
   ring (earlier versions kept 4 snapshots per slot there), since its bots
   and local client build a snapshot every client frame. Latched: takes
   effect on the next map load or ``map_restart``. A client keeps only the
   last 2048 entities itself: once snapshots average more than about 68
   entities, a delta from far back can be past them, and such a client gets
   a full snapshot right away rather than a delta it would drop. The ring takes
   sv_maxclients x 32 x value x 296 bytes, rounded up to a power of two
   (exact for 8, 16 or 32 slots; 17 to 31 slots cost as much as 32), in KB
   and MB of 1024:

   | 64: 592 KB per slot, 18.5 MB for 32 slots
   | 128: 1.2 MB per slot, 37 MB for 32 slots, 9.25 MB for 8
   | 256: 2.3 MB per slot, 74 MB for 32 slots
   | 512: 4.6 MB per slot, 148 MB for 32 slots
   | 1024: 9.3 MB per slot, 296 MB for 32 slots

   When a ring that large can't be allocated (32-bit builds), a smaller one
   is used and a warning is printed.

==================
Undocumented Cvars
==================

* com_maxfpsMinimized
* com_maxfpsUnfocused
* in_nograb
* mv_coloredTextShadows
* net_dropsim (dev cvar)
* net_enabled
* r_allowsoftwaregl
* r_convertModelBones
* r_loadSkinsJKA
* r_noborder
* r_centerWindow
* s_sdlBits
* s_sdlSpeed
* s_sdlChannels
* s_sdlDevSamps
* s_sdlMixSamps

=============
Other Changes
=============

* Demo tools, only active during demo playback:

  - ``demo_pause``, ``demo_speed <x>``, ``demo_faster``, ``demo_slower`` and
    ``demo_step [ms]`` (advance a paused demo). Slow motion now plays at the
    requested speed instead of getting stuck at 1 ms of game time per frame.
  - ``demo_freecam``: fly freely through the demo with the movement keys and
    the mouse; sound and effects follow the camera. It starts as the game's
    own view; once it moves or turns, or the recorded player does, it backs
    off a little behind the recorder's head and shows the recorder's own
    body. The recorder's own sounds stay at full volume.
  - Camera paths: ``cam_add`` records a key (position, angles, fov, speed)
    at the current demo time, ``cam_play`` follows the smooth path through the
    keys, with smooth turns (speed keys make slow motion ramps), ``cam_del [index]``,
    ``cam_clear``, ``cam_list``, ``cam_save <name>`` and ``cam_load <name>``
    (demos/<name>.cam).
  - ``photomode`` pauses the demo, frees the camera and hides the HUD; again
    restores everything. It starts as the game's view, view weapon
    included; moving the camera or stepping the demo backs it off behind
    the player, as ``demo_freecam`` does. During ``cam_play``, ``photomode``
    and ``demo_freecam`` start from the path's current view.

* ``video_mp4 [name]`` records the demo being played to videos/<name>.mp4
  (H.264 with BT.709 colors, AAC sound from the software mixer) through
  ffmpeg, which must be in the PATH, next to the game on Windows, or in the
  game's directory, /usr/local/bin or /opt/homebrew/bin on Linux and macOS;
  ``stopvideo`` ends it (adding the sound to a long recording takes a
  while: the screen counts the seconds, and the window stays responsive).
  Escape during that wait stops ffmpeg: while it finishes the video, the
  video is lost and its sound kept in videos/<name>.mp4.wav; while it adds
  the sound, the video is kept without it, the sound in that file.
  Names are up to 42 letters, digits, '_', '-' and '.'. When ffmpeg
  fails, its messages are in videos/<name>.mp4.log. The frame rate comes
  from ``cl_aviFrameRate``, the quality from ``cl_mp4Crf`` (default 18, lower
  is better, 0 - 51) and ``cl_mp4Preset`` (x264 preset, default "medium").
* ``video`` and ``video_mp4``: a sound starts on the video frame where it was
  played, whatever the real frame rate (it used to be off by up to 0.2 s,
  depending on the real frame rate).
* ``cl_aviMotionBlur N`` (2 - 32, default 0): ``video`` and ``video_mp4`` run
  N game frames per video frame and blend them, for real motion blur (the
  window shows the frames as they come). Needs ``r_fbo 1``; recording takes
  N times longer. At most 1000 game frames per second: 16 frames at 60 fps,
  none above 500 fps. ``cl_aviFrameRate`` and ``cl_aviMotionBlur`` are read
  when a recording starts. It replaces ``r_motionBlur`` in the video: the
  blend already covers the whole time between two video frames, and the
  trail of ``r_motionBlur`` on top would blur it twice.
* ``svrecord <client number | all> [name]`` (server console and rcon)
  records a server-side demo of a client in the game, bots included, or of
  every client in the game with ``all``: the demo that client would record
  itself, with what the server sends it (its view, the chat and the private
  messages it gets), in the client demo format of the server's game version
  (.dm_16 on 1.04, .dm_15 on 1.02 and 1.03), played with ``demo``. The file
  is demos/<name>.dm_16, demos/<name>_<client number>.dm_16 with ``all``, or
  demos/<date>-<time>_<map>_<client number>_<player name>.dm_16 without a
  name. Names are up to 42 letters, digits, '_', '-' and '.', not ending
  with '.' nor naming a Windows device (nul, con, com1...); an existing
  file is never overwritten (_2, _3... are added). The demo goes on through
  ``map_restart`` and ends when the client leaves, the map changes or the
  server stops. Clients see no difference, and the files are written outside
  the server frame, so a slow disk doesn't hold the game up. ``svrecord``
  alone lists the demos being recorded. See also ``sv_autoRecord``.
* ``svstoprecord [client number | all]`` ends the server-side demo of a
  client, or all of them (the default). ``sv_autoRecord`` doesn't record
  what it stopped again before the next map; with ``all``, that includes
  the clients it hasn't started recording yet, but not those who connect
  later.
* ``screenshot_png [name | silent]`` takes a lossless PNG screenshot.
* ``testscene <map> [x y z [yaw [pitch]]] [dlight | dlights] [spin] [mirror]``
  draws a map from a fixed camera while disconnected, in place of the main
  menu and without the game modules, to try renderer settings (the renderer
  smoke test uses it); ``testscene off`` or Escape brings the menu back.
  ``dlight`` adds a dynamic light in front of the camera; ``dlights`` adds it
  after 40 others behind the camera, past the classic limit of 32 lights
  (``r_dlightPriority``). ``spin`` turns the camera, and ``video`` and
  ``video_mp4`` work there too, to try the video settings; the recording
  stops with the scene. ``mirror`` shows the map's mirrors (its
  misc_portal_surface entities without a camera), as the game does.
* ``benchmark <demo> [runs] [warmup] [tag]`` plays a demo in timedemo mode
  several times without the 1000 fps cap and prints the average fps, frame
  time percentiles and the 1% low per run and pooled; it writes every frame
  time to benchmarks/<demo>_<tag>.csv and the summary to a .txt file.
  ``benchmark stop`` aborts it. The first run starts right away and the
  commands after ``benchmark`` in a script keep running meanwhile (a
  ``quit`` there cuts it short); to quit or go on once the results are
  written, set ``nextdemo`` first, as in ``set nextdemo quit; benchmark mydemo``.
* ``r_speeds 8`` prints the draw calls, texture binds and state changes of
  each frame.
* ``serverstats [seconds]`` shows what the server frames of the last seconds
  cost (60 by default, as far back as the last 8192 frames go): for each
  stage of a frame (packets received, pings, bot AI, game, building and
  sending snapshots, the rest) and for their total, the average, median,
  95th and 99th percentiles and maximum in milliseconds. Then the load (the
  share of the time the server was busy), the frames that took longer than a
  game frame (1000 / sv_fps ms), the catch-up frames (several game frames at
  once because the server fell behind, as after a map load; the frames paced
  at sv_hibernateFps count apart), the packets received, and the snapshots
  sent with the size of their data, their entities and how many were full
  (not delta compressed), and of those, how many because the client's delta
  base was gone. A frame is one that ran the game, with the packets handled
  before it. ``sv_statsLog 1`` logs the same every second. The time of the
  command itself (printing the table), like that of any rcon command,
  counts in the packets stage of the frame that runs it.
* New command ``preset classic|enhanced|ultra|competitive|movie`` sets a group
  of visual cvars in one go and restarts the renderer if needed, once, before
  the next frame is drawn: in a script or bind, the commands after a ``wait``
  run with the preset applied, a chain of presets restarts the renderer once,
  and a latched cvar set right after the preset is applied with it. Like
  ``vid_restart``, that restart drops a capture asked for earlier in the same
  frame (``screenshot_png`` just before ``preset``): put a ``wait`` between
  them. Every
  preset sets the whole group (what it doesn't change goes back to the
  default), so ``preset classic`` is the original look. It works in
  autoexec.cfg too. ``preset`` alone lists them. In the menus, Setup >
  Video picks one (Graphics Preset): Apply Changes runs it with ``preset
  pending``, after the other changes of the video pages. Setup > Advanced
  has anti-aliasing, post-processing, HDR, bloom, color grading, per-pixel
  lights, glow quality, widescreen fov, frame latency and GL extensions;
  like on the retail video page, the options that need a video restart
  wait for Apply Changes.
* ``r_fullscreen 2`` is a borderless fullscreen window at the desktop
  resolution, without a display mode change. Alt+Enter toggles between
  windowed and the last fullscreen mode, remembered across sessions in
  ``r_fullscreenLast``.
* ``r_finish 0`` now also applies to menu and loading frames.
* ``clientstats [reset]`` (server) lists, for each client over the last
  second, the packets received, the usercmds run (cmd/s) and those dropped
  by ``sv_maxUsercmdRate`` (drop/s; received = run + dropped), the
  microseconds the game module spent running
  them (``GAME_CLIENT_THINK``), with the highest values and the usercmds
  dropped since the client connected, which ``reset`` clears. Bots move in
  the game frame, so they show little time there. The output of ``status``
  does not change.
* The server answers packets from addresses it doesn't know with at most 10
  ``disconnect`` messages per second per address, after 10 at once, instead
  of one per packet, so it can no longer bounce a flood of packets with a
  spoofed source at someone.
* On Windows 11, the dedicated server keeps the 1 ms timer resolution it
  asks for when none of its windows can be seen (a hidden or minimized
  console, a service). Windows used to ignore it there, and the server
  slept in steps of 15.6 ms: each frame of a 40 Hz server could start up
  to 15 ms late, and at ``sv_fps 125`` without players, 790 of the 1086
  frames of 15 s were catch-up frames (two game frames at once), against 1
  or 2 now.
* cl_avidemo replaced by cl_aviFrameRate
* cl_conspeed renamed to con_speed

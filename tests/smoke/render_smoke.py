#!/usr/bin/env python3
"""Headless renderer smoke test of the post-processing (r_fbo, r_hdr, r_bloom).

Draws the generated ci_box room with the testscene command (no cgame or
retail assets needed) under several settings, with SDL's offscreen video
driver and software OpenGL, and checks the screenshots:
  - the scene shows in place of the full screen main menu
  - rendering offscreen (r_fbo 1) gives the same image as the back buffer,
    and the same dynamic glow within its extra precision
  - bloom brightens the wall around the lamp and leaves the rest alone
  - in HDR the bloom of the red strips stays red instead of washing out
  - every effect at once with MSAA runs without a GL error
  - per-pixel dynamic lights (r_dlightMode 1) light the wall and floor near
    the light without the classic vertical smear above it
  - the lights of r_dlightMode 2 cast shadows (r_dlightShadows): that of a
    post on the wall and that of a grate, which keeps its hole, where they
    should be and nowhere else; with MSAA and r_renderScale 2 too, and after
    r_dlightShadows changes in a running game
  - with r_fbo the color grade tints the 3D view as before but no longer the
    console drawn over it
  - past 32 dynamic lights, r_dlightPriority keeps the visible one that the
    classic first come first served limit drops
  - video records the spinning scene at its fixed frame rate and stops with
    testscene off, which brings the menu back
  - r_motionBlur: in videos of the spinning scene at 60 and 240 fps, and in
    slow motion with less than a millisecond of game time per frame, each
    frame is the running average of the sharp frames, weighted by the game
    time between them, so the trail lasts as long in all of them; it also
    blurs with HDR and bloom
  - r_renderScale 2, 1.5 and 0.5 render at that scale times the window's
    size (screenshots included), also when the scale changes through a
    renderer restart that keeps the window, and look the same once brought
    back to it, bloom halo included; the window shows the frame filtered as
    designed (r_screenshotWindowSize reads it)
  - at r_renderScale 2 and 0.6 the console text and the debug graph keep
    their size in the window: 8 pixels per character and 16 per line to the
    nearest pixel of the frame, a 32 pixel graph
  - a mirror shows the lamp behind the camera, which glows in it with r_fbo
    0 and 1 alike (MSAA too), and the glow leaves the view around the
    mirror alone: no halo past its edge; with a global fog too

usage: render_smoke.py <jk2mvmp> <directory holding the built base/> <work dir>
"""

import glob
import math
import os
import re
import shutil
import struct
import subprocess
import sys

sys.dont_write_bytecode = True   # no __pycache__ in the source tree
from client_smoke import FATAL_MARKERS, exit_error, read_tga  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
SCENE = ['+testscene', 'ci_box', '-256', '0', '96']
# close to the wall, with a dynamic light between the camera and the wall
DLIGHT_SCENE = ['+testscene', 'ci_box', '200', '0', '96', '0', '0', 'dlight']

RUNS = {
    'classic': [],
    'fbo': ['+set', 'r_fbo', '1'],
    'glow': ['+set', 'r_DynamicGlow', '1'],
    'glow_fbo': ['+set', 'r_DynamicGlow', '1', '+set', 'r_fbo', '1'],
    'bloom': ['+set', 'r_fbo', '1', '+set', 'r_bloom', '1'],
    'hdr_bloom': ['+set', 'r_fbo', '1', '+set', 'r_hdr', '1', '+set', 'r_bloom', '1'],
    'all': ['+set', 'r_fbo', '1', '+set', 'r_hdr', '1', '+set', 'r_bloom', '1', '+set', 'r_DynamicGlow', '1',
            '+set', 'r_ext_multisample', '4', '+set', 'r_motionBlur', '1'],
    'scale2': ['+set', 'r_fbo', '1', '+set', 'r_bloom', '1', '+set', 'r_renderScale', '2'],
    'scale05': ['+set', 'r_fbo', '1', '+set', 'r_bloom', '1', '+set', 'r_renderScale', '0.5'],
    # started at 2, then 1.5 from the renderer restart of testscene, which
    # keeps the window. '+set' lines also apply before the renderer starts,
    # the last one winning; seta only runs in its turn.
    'scale15': ['+set', 'r_fbo', '1', '+set', 'r_renderScale', '2', '+seta', 'r_renderScale', '1.5'],
}
# r_renderScale run: (render scale, run at scale 1 it must look like)
SCALE_RUNS = {'scale2': (2, 'bloom'), 'scale05': (0.5, 'bloom'), 'scale15': (1.5, 'fbo')}
# with the console open over the bottom of the view
CONSOLE = ['+toggleconsole', '+wait', '40']
# console text and debug graph at a render scale, measured in the window:
# two lines of Ms, 60 then 20, alone in the console (fully open after 150
# frames) over the timegraph's 32 pixel band
TEXT_RUNS = {'text1': 1, 'text2': 2, 'text06': 0.6}
LONG_LINE, SHORT_LINE = 60, 20
GRAPH_HEIGHT = 32
GRADE_RUNS = {
    'console': [],
    'noir_classic': ['+set', 'r_colorGrade', 'noir'],
    'noir_view': ['+set', 'r_colorGrade', 'noir', '+set', 'r_fbo', '1'],
}
DLIGHT_RUNS = {
    'nodlight': (['+testscene', 'ci_box', '200', '0', '96', '0', '0'], []),
    'dlight_classic': (DLIGHT_SCENE, ['+set', 'r_dlightMode', '0']),
    'dlight_pixel': (DLIGHT_SCENE, ['+set', 'r_dlightMode', '1']),
    'dlight_room': (DLIGHT_SCENE, ['+set', 'r_dlightMode', '2']),
    # the light in front comes after 40 lights behind the camera
    'crowd_classic': (DLIGHT_SCENE[:-1] + ['dlights'], ['+set', 'r_dlightPriority', '0']),
    'crowd': (DLIGHT_SCENE[:-1] + ['dlights'], ['+set', 'r_dlightPriority', '1']),
}
# the same view in ci_shadow, with what casts shadows in front of the wall
SHADOW_SCENE = ['+testscene', 'ci_shadow', '200', '0', '96', '0', '0']
SHADOW_ROOM = ['+set', 'r_dlightMode', '2']
SHADOW_RUNS = {
    'shadow_nolight': (SHADOW_SCENE, [], ()),
    'shadow_off': (SHADOW_SCENE + ['dlight'], SHADOW_ROOM + ['+set', 'r_dlightShadows', '0'], ()),
    'shadow_on': (SHADOW_SCENE + ['dlight'], SHADOW_ROOM, ()),
    'shadow_scale2': (SHADOW_SCENE + ['dlight'], SHADOW_ROOM + [
        '+set', 'r_fbo', '1', '+set', 'r_ext_multisample', '4', '+set', 'r_renderScale', '2'], ()),
    # none, then a texture for 8 lights, then one for 2
    'shadow_change': (SHADOW_SCENE + ['dlight'], SHADOW_ROOM + ['+set', 'r_dlightShadows', '0'], (
        '+seta', 'r_dlightShadows', '8', '+wait', '5', '+seta', 'r_dlightShadows', '2', '+wait', '5')),
}
# in front of the mirror on the back wall, looking at it: it shows the room
# behind the camera, the lamp cut in two by its edge in the middle of the view
MIRROR_SCENE = ['+testscene', 'ci_box', '-300', '0', '208', '180', '0', 'mirror']
# the same in ci_fog, whose global fog makes each view with glow clear the
# screen to its color first: not over the mirror view drawn just before
FOG_MIRROR_SCENE = ['+testscene', 'ci_fog', '-300', '0', '208', '180', '0', 'mirror']
MIRROR_RUNS = {
    'mirror': (MIRROR_SCENE, []),
    'mirror_fbo': (MIRROR_SCENE, ['+set', 'r_fbo', '1']),
    'mirror_glow': (MIRROR_SCENE, ['+set', 'r_DynamicGlow', '1']),
    'mirror_glow_fbo': (MIRROR_SCENE, ['+set', 'r_DynamicGlow', '1', '+set', 'r_fbo', '1']),
    'mirror_glow_msaa': (MIRROR_SCENE, ['+set', 'r_DynamicGlow', '1', '+set', 'r_fbo', '1',
                                        '+set', 'r_ext_multisample', '4']),
    'mirror_fog_glow': (FOG_MIRROR_SCENE, ['+set', 'r_DynamicGlow', '1']),
}
# uncompressed video of the spinning scene from its first frame: the camera
# starts 20 degrees right of the lamp and turns left, so the lamp crosses
# the view; the run ends on the menu after testscene off
VIDEO_ARGS = ['+set', 'cl_aviMotionJpeg', '0', '+set', 'cl_aviFrameRate', '30']
VIDEO_SCENE = ['+testscene', 'ci_box', '-256', '0', '96', '-20', '0', 'spin', '+video', 'ci_spin']
VIDEO_AFTER = ['+testscene', 'off', '+wait', '40']
# r_motionBlur: the spinning scene recorded sharp and blurred
# (videos/<run name>.avi), over the band of the wall where the lamp and the
# yellow strip leave their trails: (frames per second, timescale, settings)
MOTION_TIME = 12.0
MOTION_VIDEOS = {
    'motion60': (60, 1.0, []),
    'motion240': (240, 1.0, []),
    'motionslow': (60, 0.05, []),
    # not compared with the sharp frames: the tone mapping follows the blend
    'motionhdr': (60, 1.0, ['+set', 'r_hdr', '1', '+set', 'r_bloom', '1']),
}
MOTION_RUNS = {'%s_%d' % (video, blur): (video, blur) for video in MOTION_VIDEOS for blur in (0, 1)}
MOTION_ROWS = (130, 260)

# 640x480 screen areas, top-down
WALL_NEAR_LAMP = (350, 175, 375, 200)
WALL_NEAR_RED = (205, 170, 222, 220)
# between the red strips and the lamp, where a bloom of the wrong size shows most
WALL_BETWEEN_LIGHTS = (256, 175, 290, 200)
FLOOR = (100, 400, 540, 470)
# in the dynamic light scene: the wall right behind the light, the wall far
# above it (out of its radius), the floor under it
WALL_AT_LIGHT = (312, 274, 328, 288)
WALL_ABOVE_LIGHT = (312, 6, 328, 22)
FLOOR_UNDER_LIGHT = (300, 440, 340, 470)
# in the shadow scene, on the wall at the height of the light: the shadow of
# the post, next to it, the shadow of the grate (seen through its hole), and
# what its hole lets through
POST_SHADOW = (238, 274, 253, 288)
BESIDE_POST = (200, 274, 222, 288)
GRATE_SHADOW = (385, 274, 413, 288)
GRATE_HOLE = (432, 274, 470, 288)
# with the console open: its background, and the view under it
CONSOLE_BACK = (100, 60, 540, 200)
VIEW_UNDER_CONSOLE = (100, 400, 540, 470)
# pure green in the stub's full screen main menu (make_stub_base.py), under
# the half console and above the menu's bottom band
MENU_PROBE = (280, 300, 360, 380)
# in the mirror scene the mirror covers x 320-628, y 68-412, and the lamp's
# reflection x 307-333, y 227-253, of which the mirror shows the right half
MIRROR_LAMP = (322, 231, 331, 249)
LAMP_OUTSIDE = (309, 231, 318, 249)     # where the left half would be: the bare wall
MIRROR_HALO = (334, 222, 350, 258)      # right of the lamp's reflection, in the mirror


def outside_mirror(x, y):
    # the view around the mirror, a few pixels off its edges
    return x < 316 or x > 632 or y < 64 or y > 416


class Shot:
    def __init__(self, path):
        self.width, self.height, bpp, self.pixels = read_tga(path)
        self.step = bpp // 8

    @classmethod
    def frame(cls, width, height, pixels):
        """An uncompressed video frame, also bottom-up BGR rows."""
        shot = cls.__new__(cls)
        shot.width, shot.height, shot.step, shot.pixels = width, height, 3, pixels
        return shot

    def rgb(self, x, y):
        # bottom-up rows, BGR(A)
        i = ((self.height - 1 - y) * self.width + x) * self.step
        return self.pixels[i + 2], self.pixels[i + 1], self.pixels[i]

    def mean(self, box):
        x0, y0, x1, y1 = box
        total = [0, 0, 0]
        for y in range(y0, y1):
            for x in range(x0, x1):
                for c, v in enumerate(self.rgb(x, y)):
                    total[c] += v
        n = (x1 - x0) * (y1 - y0)
        return [t / n for t in total]

    def mean_at(self, box):
        """The mean of a box in 640x480 pixels: the r_renderScale runs take
        their screenshots at the render size."""
        sx, sy = self.width / 640.0, self.height / 480.0
        x0, y0, x1, y1 = box
        return self.mean((int(x0 * sx), int(y0 * sy), int(x1 * sx), int(y1 * sy)))

    def shows_menu(self):
        r, g, b = self.mean_at(MENU_PROBE)
        return g > 200 and r < 20 and b < 20

    def lamp_yaw(self):
        """Camera yaw in the video scene, from where the lamp shows: it is
        the only pure white, straight ahead at yaw 0, and the view is 90
        degrees wide. None without the lamp."""
        xs = [x for y in range(100, 260, 2) for x in range(0, self.width, 2) if min(self.rgb(x, y)) >= 250]
        if not xs:
            return None
        half = self.width / 2
        return math.degrees(math.atan((sum(xs) / len(xs) - half) / half))


def read_avi(path):
    """The video frames of an uncompressed engine AVI."""
    with open(path, 'rb') as f:
        data = f.read()
    avih = data.find(b'avih')
    width, height = struct.unpack('<2I', data[avih + 40:avih + 48])
    frames = []
    pos = data.find(b'movi') + 4
    while pos + 8 <= len(data):
        chunk, size = data[pos:pos + 4], struct.unpack('<I', data[pos + 4:pos + 8])[0]
        if chunk == b'idx1':
            break
        if chunk == b'00dc':
            frames.append(Shot.frame(width, height, data[pos + 8:pos + 8 + size]))
        pos += 8 + size + (size & 1)
    return frames


def motion_run(name, video, blur):
    """A run recording the spinning scene for about 35 frames, with or without
    r_motionBlur."""
    fps, timescale, settings = MOTION_VIDEOS[video]
    args = ['+set', 'cl_aviMotionJpeg', '0', '+set', 'cl_aviFrameRate', str(fps), '+set', 'r_fbo', '1',
            '+set', 'r_motionBlur', str(blur), '+set', 'r_motionBlurTime', '%g' % MOTION_TIME,
            '+set', 'timescale', '%g' % timescale] + settings
    scene = ['+testscene', 'ci_box', '-256', '0', '96', '-20', '0', 'spin', '+video', name]
    return name, args, scene, ['+wait', '40'] + VIDEO_AFTER


def motion_shares(fps, timescale, frames):
    """Share of each of the first frames of a video in the motion blur of the
    last one: the first frame starts the blend, each next one goes in with
    1 - exp(-dt / r_motionBlurTime), dt the game time since the previous one,
    fractions of a millisecond included."""
    shares, dt = [], 1000.0 / fps * timescale
    for n in range(frames):
        w = 1.0 - math.exp(-dt / MOTION_TIME) if n else 1.0
        shares = [s * (1.0 - w) for s in shares] + [w]
    return shares


def motion_compare(sharp, blurred, shares):
    """Over the band of the wall in the last frame: the largest and mean
    difference between the blurred frame and the sharp frames averaged with
    the shares, and the mean difference between the blurred and sharp frames
    (how much it blurred). The blend works before the gamma pass, where the
    lamp is brighter than white: pixels that a frame of the average shows at
    full brightness are left out of the first two."""
    last = len(shares) - 1
    used = [(n, s) for n, s in enumerate(shares) if s > 1e-4]
    width, height = sharp[last].width, sharp[last].height
    largest = total = count = blur = samples = 0
    for y in range(MOTION_ROWS[0], MOTION_ROWS[1], 2):
        row = (height - 1 - y) * width * 3      # bottom-up rows
        expected = [0.0] * (width * 3)
        bright = [False] * width
        for n, share in used:
            pixels = sharp[n].pixels[row:row + width * 3]
            for i in range(width * 3):
                expected[i] += share * pixels[i]
                if pixels[i] >= 250:
                    bright[i // 3] = True
        got = blurred[last].pixels[row:row + width * 3]
        now = sharp[last].pixels[row:row + width * 3]
        for i in range(width * 3):
            blur += abs(got[i] - now[i])
            samples += 1
            if not bright[i // 3]:
                d = abs(got[i] - expected[i])
                largest = max(largest, d)
                total += d
                count += 1
    return largest, total / max(count, 1), blur / samples


def compare_where(a, b, where):
    """Number of differing pixels at the (x, y) top-down where says."""
    return sum(1 for y in range(a.height) for x in range(a.width) if where(x, y) and a.rgb(x, y) != b.rgb(x, y))


def compare(a, b):
    """Number of differing pixels and the largest channel difference."""
    differing = largest = 0
    for i in range(0, min(len(a.pixels), len(b.pixels)), a.step):
        d = max(abs(a.pixels[i + c] - b.pixels[i + c]) for c in range(3))
        if d:
            differing += 1
            largest = max(largest, d)
    return differing, largest


def shown_shot(name):
    """Commands writing render_<name>_shown: the window, as the frame of
    r_renderScale is shown in it (seta, see 'scale15')."""
    return ['+seta', 'r_screenshotWindowSize', '1', '+screenshot_tga', 'render_%s_shown' % name, '+wait', '5',
            '+seta', 'r_screenshotWindowSize', '0']


def text_args(scale):
    return ['+set', 'r_fbo', '1', '+set', 'r_renderScale', str(scale), '+set', 'timegraph', '1']


def text_after(name):
    return ['+clear', '+echo', 'M' * LONG_LINE, '+echo', 'M' * SHORT_LINE, '+toggleconsole', '+wait', '150'] + \
        shown_shot(name)


def console_metrics(shot):
    """In a window capture of a text run: the line pitch and character width
    of the console's two lines of Ms, and the height of the debug graph's
    black band, in window pixels; None for what isn't found."""
    def bright(x, y):
        return max(shot.rgb(x, y)) > 128
    # the console's dark background, right of both lines; its blurred
    # border and the white edges of the stub's image are left out
    rows = [y for y in range(shot.height // 2) if max(shot.rgb(560, y)) < 80]
    long_rows = [y for y in rows if any(bright(x, y) for x in range(420, 480))]
    short_rows = [y for y in rows if any(bright(x, y) for x in range(100, 160)) and y not in long_rows]
    pitch = width = None
    if long_rows and short_rows:
        pitch = short_rows[0] - long_rows[0]
        right = [max([x for y in r for x in range(60, 560) if bright(x, y)]) for r in (long_rows, short_rows)]
        width = (right[0] - right[1]) / float(LONG_LINE - SHORT_LINE)
    graph = sum(1 for y in range(shot.height)
                if sum(1 for x in range(0, shot.width, 4) if max(shot.rgb(x, y)) < 8) > shot.width // 8)
    return pitch, width, graph


def offscreen_inits(log):
    """(render size, window size it is shown at or None) of each r_fbo start."""
    inits = []
    for inside in re.findall(r'rendering offscreen \(([^)]*)\)', log):
        shown = re.search(r'scaled to (\d+x\d+)', inside)
        inits.append((inside.split(',')[0].strip(), shown.group(1) if shown else None))
    return inits


def show_taps(shown, frame):
    """For each window pixel along one axis, the texels of the frame that the
    show pass of r_renderScale averages, and their weights: two bilinear
    taps a quarter of the pixel's footprint either side of its center when
    shrinking (R_RenderScaleBoxOffset), both on the center when enlarging,
    kept between the centers of the edge texels."""
    ratio = frame / shown
    offset = ratio / 4 if ratio > 1 else 0.0
    taps = []
    for i in range(shown):
        weights = {}
        for s in ((i + 0.5) * ratio - offset, (i + 0.5) * ratio + offset):
            s = min(max(s, 0.5), frame - 0.5) - 0.5
            i0 = int(s)
            for texel, w in ((i0, 1 - (s - i0)), (min(i0 + 1, frame - 1), s - i0)):
                weights[texel] = weights.get(texel, 0.0) + w / 2
        taps.append(list(weights.items()))
    return taps


def compare_shown(frame, window, step=3):
    """Largest and mean channel difference between the window and the frame
    filtered as the show pass does it, on every step-th pixel each way (rows
    are bottom-up in both, as in GL)."""
    xs, ys = show_taps(window.width, frame.width), show_taps(window.height, frame.height)
    largest = total = count = 0
    for y in range(0, window.height, step):
        for x in range(1, window.width, step):
            expected = [0.0, 0.0, 0.0]
            for ty, wy in ys[y]:
                for tx, wx in xs[x]:
                    i = (ty * frame.width + tx) * frame.step
                    for c in range(3):
                        expected[c] += wx * wy * frame.pixels[i + c]
            j = (y * window.width + x) * window.step
            for c in range(3):
                d = abs(window.pixels[j + c] - expected[c])
                largest = max(largest, d)
                total += d
                count += 1
    return largest, total / count


def run(client, work, name, args, scene=SCENE, after=()):
    env = dict(os.environ, SDL_VIDEODRIVER='offscreen', LIBGL_ALWAYS_SOFTWARE='1', JK2MV_NO_DIALOG='1')
    for cfg in ('jk2mvconfig.cfg', 'jk2mvglobal.cfg'):   # archived r_ settings of the previous run
        path = os.path.join(work, 'base', cfg)
        if os.path.exists(path):
            os.remove(path)
    cmd = [client, '+set', 'fs_basepath', work, '+set', 'fs_homepath', work,
           '+set', 'r_allowsoftwaregl', '1', '+set', 'r_fullscreen', '0', '+set', 'r_mode', '3',
           '+set', 's_initsound', '0', '+set', 'com_introplayed', '1', '+set', 'con_notifytime', '0',
           '+set', 'r_ignoreGLErrors', '0'] + args + \
          ['+wait', '60'] + scene + ['+wait', '30'] + list(after) + [ '+screenshot_tga', 'render_' + name, '+wait', '5', '+quit']
    try:
        proc = subprocess.run(cmd, cwd=work, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              timeout=180)
        rc, out = proc.returncode, proc.stdout.decode('latin-1')
    except subprocess.TimeoutExpired as e:
        rc, out = 'timeout', (e.stdout or b'').decode('latin-1')
    log = re.sub(r'\x1b\[[0-9;]*m', '', out)
    log = re.sub(r'^\d{4}-\d\d-\d\d \d\d:\d\d:\d\d ', '', log, flags=re.M)
    with open(os.path.join(work, 'render_%s.log' % name), 'w') as f:
        f.write(log)

    errors = []
    if exit_error(rc):
        errors.append('%s: %s' % (name, exit_error(rc)))
    for marker in FATAL_MARKERS:
        if marker in log:
            errors.append('%s: log contains %r' % (name, marker))
    if '+set r_fbo 1' in ' '.join(args) and 'rendering offscreen' not in log:
        errors.append('%s: r_fbo 1 did not render offscreen' % name)
    path = os.path.join(work, 'base', 'screenshots', 'render_%s.tga' % name)
    if not os.path.isfile(path):
        errors.append('%s: missing screenshot' % name)
        return None, errors, log
    return Shot(path), errors, log


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    client, built, work = (os.path.abspath(a) for a in sys.argv[1:])
    subprocess.check_call([sys.executable, os.path.join(HERE, 'make_stub_base.py'), work, built])
    for lib in glob.glob(os.path.join(built, 'jk2mvmenu_*')):
        shutil.copy(lib, work)

    shots, shown, logs, errors, last_log = {}, {}, {}, [], ''
    runs = [(name, args, SCENE, shown_shot(name) if name in SCALE_RUNS else ()) for name, args in RUNS.items()]
    runs += [(name, args, scene, ()) for name, (scene, args) in DLIGHT_RUNS.items()]
    runs += [(name, args, scene, after) for name, (scene, args, after) in SHADOW_RUNS.items()]
    runs += [(name, args, SCENE, CONSOLE) for name, args in GRADE_RUNS.items()]
    runs += [(name, args, scene, ()) for name, (scene, args) in MIRROR_RUNS.items()]
    runs.append(('video', VIDEO_ARGS, VIDEO_SCENE, VIDEO_AFTER))
    runs += [(name, text_args(scale), SCENE, text_after(name)) for name, scale in TEXT_RUNS.items()]
    runs += [motion_run(name, video, blur) for name, (video, blur) in MOTION_RUNS.items()]
    for name, args, scene, after in runs:
        shot, errs, log = run(client, work, name, args, scene, after)
        if name in SCALE_RUNS or name in TEXT_RUNS:
            path = os.path.join(work, 'base', 'screenshots', 'render_%s_shown.tga' % name)
            if os.path.isfile(path):
                shown[name] = Shot(path)
            else:
                errs.append('%s: missing screenshot of the window' % name)
        errors += errs
        logs[name] = log
        if errs:
            last_log = log
        if shot:
            shots[name] = shot

    def check(condition, message):
        if not condition:
            errors.append(message)

    # a frame that reopens the full screen main menu hides the scene, as the
    # retail menus did (the video runs end on the menu)
    covered = sorted(name for name, shot in shots.items()
                     if name != 'video' and name not in MOTION_RUNS and shot.shows_menu())
    check(not covered, 'the main menu hides the test scene: %s' % ', '.join(covered))

    if len(shots) == len(runs):
        # the offscreen glow keeps 16 bits between its blur passes where the
        # copies of the classic one go through the 8-bit back buffer
        for a, b, max_pixels, max_diff in (('classic', 'fbo', 640 * 480 // 200, 2),
                                           ('glow', 'glow_fbo', 640 * 480 // 50, 4)):
            differing, largest = compare(shots[a], shots[b])
            print('%s vs %s: %d pixels differ, by up to %d' % (a, b, differing, largest))
            check(differing <= max_pixels and largest <= max_diff,
                  '%s and %s differ: %d pixels, up to %d' % (a, b, differing, largest))

        classic = shots['classic']
        wall = classic.mean(WALL_NEAR_LAMP)
        check(wall[0] > 60, 'the test scene was not drawn (wall %s)' % wall)
        for name in ('bloom', 'hdr_bloom', 'all'):
            floor_diff = max(abs(p - q) for p, q in zip(shots[name].mean(FLOOR), classic.mean(FLOOR)))
            check(floor_diff <= 1.0, '%s changed the floor by %.1f' % (name, floor_diff))
        bloom = shots['bloom'].mean(WALL_NEAR_LAMP)
        print('wall near the lamp: classic %.1f, bloom %.1f' % (wall[0], bloom[0]))
        check(bloom[0] >= wall[0] + 4, 'no bloom around the lamp (%.1f -> %.1f)' % (wall[0], bloom[0]))

        ldr = shots['bloom'].mean(WALL_NEAR_RED)
        hdr = shots['hdr_bloom'].mean(WALL_NEAR_RED)
        print('red halo (red - green): bloom %.1f, HDR bloom %.1f' % (ldr[0] - ldr[1], hdr[0] - hdr[1]))
        check(hdr[0] - hdr[1] >= ldr[0] - ldr[1] + 8, 'HDR bloom is not redder than 8-bit bloom')

        glow, every = shots['glow'].mean(WALL_NEAR_LAMP), shots['all'].mean(WALL_NEAR_LAMP)
        check(every[0] > glow[0], 'glow + bloom is not brighter than glow alone')

        # the light is blue: compare the blue channel with the unlit scene
        unlit = shots['nodlight']
        def gain(name, box):
            return shots[name].mean(box)[2] - unlit.mean(box)[2]
        print('dynamic light, blue gain at / above the light / floor: classic %.1f %.1f %.1f, per pixel %.1f %.1f %.1f'
              % (gain('dlight_classic', WALL_AT_LIGHT), gain('dlight_classic', WALL_ABOVE_LIGHT),
                 gain('dlight_classic', FLOOR_UNDER_LIGHT), gain('dlight_pixel', WALL_AT_LIGHT),
                 gain('dlight_pixel', WALL_ABOVE_LIGHT), gain('dlight_pixel', FLOOR_UNDER_LIGHT)))
        for name in ('dlight_classic', 'dlight_pixel'):
            check(gain(name, WALL_AT_LIGHT) >= 30, '%s does not light the wall' % name)
            check(gain(name, FLOOR_UNDER_LIGHT) >= 30, '%s does not light the floor' % name)
        check(gain('dlight_classic', WALL_ABOVE_LIGHT) >= 10, 'the classic light no longer smears (test scene changed?)')
        check(gain('dlight_pixel', WALL_ABOVE_LIGHT) <= 2, 'the per-pixel light reaches past its radius')
        print('  room light: wall +%d, above +%d, floor +%d' % tuple(
            gain('dlight_room', at) for at in (WALL_AT_LIGHT, WALL_ABOVE_LIGHT, FLOOR_UNDER_LIGHT)))
        check(gain('dlight_room', WALL_AT_LIGHT) >= 10, 'r_dlightMode 2 does not light the wall')
        check(gain('dlight_room', FLOOR_UNDER_LIGHT) >= 10, 'r_dlightMode 2 does not light the floor')
        check(gain('dlight_room', WALL_ABOVE_LIGHT) > gain('dlight_pixel', WALL_ABOVE_LIGHT) + 2,
              'r_dlightMode 2 reaches no farther than the per-pixel light')
        dark = shots['shadow_nolight']
        for name in SHADOW_RUNS:
            post, beside, grate, hole = (shots[name].mean_at(box)[2] - dark.mean_at(box)[2]
                                         for box in (POST_SHADOW, BESIDE_POST, GRATE_SHADOW, GRATE_HOLE))
            if name == 'shadow_nolight':
                continue
            print('  %s: behind the post +%.1f, beside it +%.1f, behind the grate +%.1f, its hole +%.1f'
                  % (name, post, beside, grate, hole))
            if name == 'shadow_off':
                lit = post, beside, grate, hole
                check(min(lit) >= 10, 'the light of the shadow scene is too weak for the test')
                continue
            check(post <= 1, '%s: the post casts no shadow' % name)
            check(grate <= 1, '%s: the grate casts no shadow' % name)
            check(abs(beside - lit[1]) <= 1.5, '%s: a shadow next to that of the post' % name)
            check(abs(hole - lit[3]) <= 1.5, '%s: the hole of the grate casts a shadow' % name)
        print('41st dynamic light, blue gain on the wall: first come first served %.1f, by priority %.1f'
              % (gain('crowd_classic', WALL_AT_LIGHT), gain('crowd', WALL_AT_LIGHT)))
        check(gain('crowd_classic', WALL_AT_LIGHT) <= 1, 'the classic limit kept the 41st light (test no longer meaningful)')
        check(abs(gain('crowd', WALL_AT_LIGHT) - gain('dlight_classic', WALL_AT_LIGHT)) <= 1,
              'r_dlightPriority did not keep the visible light')

        plain, graded, view = shots['console'], shots['noir_classic'], shots['noir_view']
        print('console background: plain %s, noir %s, noir with r_fbo %s' % (
            [round(c) for c in plain.mean(CONSOLE_BACK)], [round(c) for c in graded.mean(CONSOLE_BACK)],
            [round(c) for c in view.mean(CONSOLE_BACK)]))
        check(max(abs(p - q) for p, q in zip(view.mean(CONSOLE_BACK), plain.mean(CONSOLE_BACK))) <= 1,
              'with r_fbo the grade still tints the console')
        check(max(abs(p - q) for p, q in zip(graded.mean(CONSOLE_BACK), plain.mean(CONSOLE_BACK))) >= 5,
              'noir does not change the console without r_fbo (test no longer meaningful)')
        view_floor, graded_floor = view.mean(VIEW_UNDER_CONSOLE), graded.mean(VIEW_UNDER_CONSOLE)
        check(max(abs(p - q) for p, q in zip(view_floor, graded_floor)) <= 3,
              'the graded view differs with r_fbo: %s vs %s' % (view_floor, graded_floor))
        check(max(view_floor) - min(view_floor) <= 2, 'noir left color in the view: %s' % view_floor)

        # the mirror view's glow keeps to the mirror: the lamp's reflection
        # glows the same with r_fbo 0 and 1, and nothing glows in the view
        # around the mirror, which the glow leaves as it is
        plain = shots['mirror']
        lamp, bare = plain.mean(MIRROR_LAMP), plain.mean(LAMP_OUTSIDE)
        print('mirror: reflected lamp %s, bare wall beside it %s' % ([round(c) for c in lamp], [round(c) for c in bare]))
        check(min(lamp) >= 150 and max(bare) <= 120, 'the mirror does not show the lamp')
        for name, ref in (('mirror_glow', 'mirror'), ('mirror_glow_fbo', 'mirror_fbo'), ('mirror_glow_msaa', None)):
            halo = shots[name].mean(MIRROR_HALO)[0] - plain.mean(MIRROR_HALO)[0]
            print('%s: glow around the reflected lamp +%.1f' % (name, halo))
            check(halo >= 3, '%s: no glow around the lamp in the mirror' % name)
            if ref:
                outside = compare_where(shots[name], shots[ref], outside_mirror)
                check(outside == 0, '%s: the glow changed %d pixels around the mirror' % (name, outside))
        differing, largest = compare(shots['mirror_glow'], shots['mirror_glow_fbo'])
        print('mirror_glow vs mirror_glow_fbo: %d pixels differ, by up to %d' % (differing, largest))
        check(differing <= 640 * 480 // 50 and largest <= 4,
              'mirror_glow and mirror_glow_fbo differ: %d pixels, up to %d' % (differing, largest))
        fog_lamp = shots['mirror_fog_glow'].mean(MIRROR_LAMP)
        print('mirror in a global fog with glow: reflected lamp %s' % [round(c) for c in fog_lamp])
        check(min(fog_lamp) >= 150, 'with a global fog and glow, the main view wiped the mirror view')

        # the recording holds the spinning scene, and stops with it
        avi = os.path.join(work, 'base', 'videos', 'ci_spin.avi')
        frames = read_avi(avi) if os.path.isfile(avi) else []
        menu = [n for n, frame in enumerate(frames) if frame.shows_menu()]
        yaws = [frame.lamp_yaw() for frame in frames]
        print('video: %d frames, camera yaw %s' % (len(frames), ' '.join(
            '%.1f' % yaw if yaw is not None else '-' for yaw in yaws)))
        check(len(frames) >= 5, 'video: %d frames recorded' % len(frames))
        check(not menu, 'video: frames %s show the main menu, not the scene' % menu)
        if len(frames) >= 5 and None not in yaws:
            # 90 degrees per second of client time, which the video steps by
            # 1/30 s per frame whatever the real frame rate
            step = (yaws[-1] - yaws[0]) / (len(frames) - 1)
            print('video: spin turns the camera %.2f degrees per frame' % step)
            check(abs(step - 3) <= 0.3, 'video: spin turns %.2f degrees per frame instead of 3' % step)
        elif frames:
            check(False, 'video: no lamp in frames %s' % [n for n, yaw in enumerate(yaws) if yaw is None])
        check(shots['video'].shows_menu(), 'testscene off did not bring the main menu back')

        # r_motionBlur: a blurred frame is the sharp frames of the same video
        # mixed in by game time, at 60 as at 240 fps and in slow motion (8-bit
        # frames and a 16-bit float blend: off by a little)
        for video, (fps, timescale, settings) in MOTION_VIDEOS.items():
            paths = [os.path.join(work, 'base', 'videos', '%s_%d.avi' % (video, blur)) for blur in (0, 1)]
            sharp, blurred = (read_avi(path) if os.path.isfile(path) else [] for path in paths)
            frames = min(len(sharp), len(blurred))
            check(frames >= 20, 'r_motionBlur, %s: %d frames recorded' % (video, frames))
            if frames < 20:
                continue
            largest, mean, blur = motion_compare(sharp, blurred, motion_shares(fps, timescale, frames))
            print('r_motionBlur, %s: frame %d blurred by %.2f on average, within %.2f (mean %.2f) of the '
                  'sharp frames mixed by game time' % (video, frames - 1, blur, largest, mean))
            check(blur >= 1.0, 'r_motionBlur, %s: the spinning scene is not blurred (%.2f)' % (video, blur))
            if not settings:
                check(largest <= 4.0 and mean <= 0.5, 'r_motionBlur, %s: up to %.2f (mean %.2f) from the sharp '
                      'frames mixed by game time' % (video, largest, mean))

        # r_renderScale: drawn at the scale times the window's size, shown at
        # the window's size, where it looks like scale 1. Each renderer start
        # scales the window's size, the restart of testscene too, which keeps
        # the window (rather than the render size it had). Around the lamp,
        # the bloom halo is as bright as at scale 1 (a chain of the render
        # size would make it half as wide at scale 2, 3.6 darker next to the
        # lamp, and twice as wide at 0.5, 3.0 brighter between the lights).
        # The window shows the frame filtered by the show pass.
        for name, (scale, ref) in SCALE_RUNS.items():
            shot = shots[name]
            size = (int(640 * scale), int(480 * scale))
            inits = offscreen_inits(logs[name])
            print('%s: renderer starts %s' % (name, inits))
            check(len(inits) >= 2 and all(window == '640x480' for _, window in inits),
                  '%s: each renderer start should scale the 640x480 window: %s' % (name, inits))
            check(inits and inits[-1][0] == '%dx%d' % size,
                  '%s: the last renderer start is not at %dx%d: %s' % (name, size[0], size[1], inits))
            check((shot.width, shot.height) == size,
                  '%s: screenshot of %dx%d instead of %dx%d' % (name, shot.width, shot.height, size[0], size[1]))
            if (shot.width, shot.height) != size:
                continue
            for area, box in (('wall near the lamp', WALL_NEAR_LAMP), ('wall between the lights', WALL_BETWEEN_LIGHTS),
                              ('floor', FLOOR)):
                scaled = tuple(int(v * scale) for v in box)
                diff = max(abs(p - q) for p, q in zip(shot.mean(scaled), shots[ref].mean(box)))
                print('%s: %s within %.1f of %s' % (name, area, diff, ref))
                check(diff <= 2.0, '%s: the %s differs from %s by %.1f' % (name, area, ref, diff))
            window = shown.get(name)
            if not window or (window.width, window.height) != (640, 480):
                check(False, '%s: the screenshot of the window is not 640x480' % name)
                continue
            largest, mean = compare_shown(shot, window)
            print('%s: the window shows the filtered frame within %.2f (mean %.2f)' % (name, largest, mean))
            check(largest <= 2.5 and mean <= 0.75,
                  '%s: the window differs from the filtered frame: up to %.2f, mean %.2f' % (name, largest, mean))

        # the console sizes its text in window pixels, then takes the nearest
        # pixel of the frame: 8x16 at scale 1, 5x10 frame pixels at 0.6
        # (8.33x16.67 in the window); before, 4x9 (6.7x15). The debug graph
        # keeps its 32 pixels.
        for name, scale in TEXT_RUNS.items():
            window = shown.get(name)
            if not window or (window.width, window.height) != (640, 480):
                check(False, '%s: the screenshot of the window is not 640x480' % name)
                continue
            pitch, width, graph = console_metrics(window)
            print('%s: console line pitch %s, character width %s, debug graph %d pixels high' % (
                name, pitch, width, graph))
            want_width, want_pitch = round(8 * scale) / scale, round(16 * scale) / scale
            check(width is not None and abs(width - want_width) <= 0.1,
                  '%s: console characters %s pixels wide instead of %.2f' % (name, width, want_width))
            check(pitch is not None and abs(pitch - want_pitch) <= 1,
                  '%s: console lines %s pixels apart instead of %.2f' % (name, pitch, want_pitch))
            check(abs(graph - GRAPH_HEIGHT) <= 1, '%s: debug graph %d pixels high instead of %d' % (
                name, graph, GRAPH_HEIGHT))

    if errors:
        print('\n'.join(last_log.splitlines()[-60:]))
        print('render smoke test FAILED:\n  ' + '\n  '.join(errors))
        sys.exit(1)
    print('render smoke test passed: offscreen path identical, bloom, HDR, per-pixel lights, view grading, test scene '
          'video, motion blur, render scale and glow in a mirror work, text and graph sizes kept, no GL error')


if __name__ == '__main__':
    main()

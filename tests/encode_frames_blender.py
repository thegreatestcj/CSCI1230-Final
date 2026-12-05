"""Blender script: PNG frames -> H.264 MP4. Used by record_clip.py when ffmpeg is not installed.

    blender -b --factory-startup --python encode_frames_blender.py -- <frames dir> <out.mp4> <fps> <width> <height>
"""

import os
import sys

import bpy

frames_dir, out_file, fps, width, height = sys.argv[sys.argv.index("--") + 1:]
files = sorted(f for f in os.listdir(frames_dir) if f.endswith(".png"))

scene = bpy.context.scene
editor = scene.sequence_editor_create()
strips = editor.strips if hasattr(editor, "strips") else editor.sequences
strip = strips.new_image("clip", os.path.join(frames_dir, files[0]), channel=1, frame_start=1)
for name in files[1:]:
    strip.elements.append(name)

scene.frame_start = 1
scene.frame_end = len(files)
scene.render.fps = int(fps)
scene.render.resolution_x = int(width)
scene.render.resolution_y = int(height)
scene.render.resolution_percentage = 100
# Frames are display-ready: no tone mapping on the way out.
scene.view_settings.view_transform = "Standard"
scene.view_settings.look = "None"
if hasattr(scene.render.image_settings, "media_type"):  # Blender 5.0 and later
    scene.render.image_settings.media_type = "VIDEO"
scene.render.image_settings.file_format = "FFMPEG"
scene.render.ffmpeg.format = "MPEG4"
scene.render.ffmpeg.codec = "H264"
scene.render.ffmpeg.constant_rate_factor = "HIGH"
scene.render.ffmpeg.audio_codec = "NONE"
scene.render.use_file_extension = False
scene.render.filepath = out_file
bpy.ops.render.render(animation=True)

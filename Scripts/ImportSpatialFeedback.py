"""Synthesize the project's two short mono UI sounds and import them into UE."""
import math
from pathlib import Path
import struct
import wave

import unreal


RATE = 48000
OUTPUT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())) / 'Readback252'
DESTINATION = '/Game/CarConfigurator/VRInput/Audio'


def synthesize(path, hover):
    duration = 0.052 if hover else 0.064
    pcm = bytearray()
    for sample in range(round(duration * RATE)):
        t = sample / RATE
        attack = 0.0045 if hover else 0.0014
        envelope = min(1.0, t / attack, (duration - t) / 0.012)
        if hover:
            body = .23 * math.sin(math.tau * 330 * t) + .06 * math.sin(math.tau * 498 * t)
            value = body * envelope * math.exp(-t / .014)
        else:
            body = .29 * math.sin(math.tau * 565 * t) * math.exp(-t / .021)
            edge = (.16 * math.sin(math.tau * 1137 * t) + .07 * math.sin(math.tau * 1864 * t)) * math.exp(-t / .006)
            value = (body + edge) * envelope
        pcm.extend(struct.pack('<h', round(value * 32767)))
    with wave.open(str(path), 'wb') as wav:
        wav.setparams((1, 2, RATE, 0, 'NONE', 'not compressed'))
        wav.writeframes(pcm)


OUTPUT.mkdir(parents=True, exist_ok=True)
tools = unreal.AssetToolsHelpers.get_asset_tools()
for name, hover in (('SW_SpatialHover', True), ('SW_SpatialConfirm', False)):
    path = OUTPUT / (name + '.wav')
    synthesize(path, hover)
    task = unreal.AssetImportTask()
    task.set_editor_property('filename', str(path))
    task.set_editor_property('destination_path', DESTINATION)
    task.set_editor_property('destination_name', name)
    task.set_editor_property('replace_existing', True)
    task.set_editor_property('automated', True)
    tools.import_asset_tasks([task])
    audio = unreal.EditorAssetLibrary.load_asset(DESTINATION + '/' + name)
    assert isinstance(audio, unreal.SoundWave), name
    audio.set_editor_property('looping', False)
    assert unreal.EditorAssetLibrary.save_loaded_asset(audio, False)
    unreal.log(f'SPATIAL_FEEDBACK_WAVE {name} {audio.get_editor_property("duration"):.3f}s')

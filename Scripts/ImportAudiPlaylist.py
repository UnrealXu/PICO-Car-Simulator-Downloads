"""Import the prepared compressed playlist into the Audi radio."""
from pathlib import Path

import unreal as u


folder = '/Game/CarConfigurator/VRCabin/CarRadio'
source = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir())) / 'CarRadio'
tools = u.AssetToolsHelpers.get_asset_tools()
for track in ('Dusk', 'Boundless', 'OnceYou', 'SheXiang', 'North'):
    name = 'SW_Radio_' + track
    task = u.AssetImportTask()
    task.set_editor_property('filename', str(source / (name + '.wav')))
    task.set_editor_property('destination_path', folder)
    task.set_editor_property('destination_name', name)
    task.set_editor_property('replace_existing', True)
    task.set_editor_property('automated', True)
    tools.import_asset_tasks([task])
    audio = u.EditorAssetLibrary.load_asset(folder + '/' + name)
    assert isinstance(audio, u.SoundWave), name
    audio.set_sound_asset_compression_type(u.SoundAssetCompressionType.OPUS)
    audio.set_editor_property('compression_quality', 80)
    audio.set_editor_property('looping', False)
    assert u.EditorAssetLibrary.save_loaded_asset(audio, False)
    print('AUDI_RADIO_TRACK', name, audio.get_editor_property('duration'))

print('AUDI_RADIO_ASSETS_READY')

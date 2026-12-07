"""Create a conservative, explicitly uncalibrated AR0234 ISP39 profile."""
import copy
import json
from pathlib import Path
import sys

source, target = map(Path, sys.argv[1:])
profile = json.loads(source.read_text())
sensor = profile['sensor_calib']
sensor['resolution'] = {'width': 1920, 'height': 1080}
# Keep the measured vendor analogue gain register fixed; do not apply an
# unrelated sensor's nonlinear gain conversion to AR0234.
sensor['Gain2Reg'] = {'GainMode': 'EXPGAIN_MODE_LINEAR',
                     'GainRange': [1, 1, 13, 0, 0, 13, 13],
                     'GainRange_len': 7, 'GainRegDBUnit': 0.3}
sensor['Time2Reg']['fCoeff'] = [0, 0, 1, 0]
for key in ('CISAgainRange', 'CISExtraAgainRange', 'CISDgainRange'):
    sensor['CISGainSet'][key] = {'Min': 1, 'Max': 1}
sensor['CISGainSet']['CISIspDgainRange'] = {'Min': 1, 'Max': 2}
sensor['CISTimeSet']['Linear']['CISTimeRegMin'] = 1
sensor['CISTimeSet']['Linear']['CISLinTimeRegMaxFac']['fCoeff'] = [1, 9]
sensor['CISTimeSet']['Linear']['CISTimeRegOdevity']['fCoeff'] = [1, 0]
sensor['CISTimeSet']['Linear']['CISTimeLinePerReg'] = 1
sensor['CISHdrSet']['hdr_en'] = 0
sensor['CISMinFps'] = 60
sensor['CISExpUpdate']['Linear'] = {'time_update': 2, 'gain_update': 2, 'dcg_update': 0}
normal = next(s for s in profile['main_scene'] if s['name'] == 'normal')
normal = copy.deepcopy(normal)
profile['main_scene'] = [normal]
profile['main_scene_len'] = 1
for sub in normal['sub_scene']:
    scene = sub['scene_isp39']
    ae = scene['ae_calib']['commCtrl']
    ae['sw_aeT_opt_mode'] = 'RK_AIQ_OP_MODE_AUTO'
    ae['frmRate']['sw_aeT_frmRate_val'] = 60.105
    scene['wb']['wbGainCtrl']['opMode'] = 'RK_AIQ_OP_MODE_MANUAL'
    scene['wb']['wbGainCtrl']['manualPara']['mode'] = 'mwb_mode_wbgain'
    scene['wb']['wbGainCtrl']['manualPara']['cfg']['manual_wbgain'] = [1, 1, 1, 1]
    # Disable foreign sensor/lens calibration, retaining demosaic and gamma.
    for key in ('ccm', 'lsc', 'lut3d'):
        scene[key]['tunning']['en'] = 0
        scene[key]['tunning']['bypass'] = 1
    for key in ('blc', 'rgbir', 'cac', 'ldc'):
        if key not in scene:
            continue
        if 'en' in scene[key]:
            scene[key]['en'] = 0
        if 'bypass' in scene[key]:
            scene[key]['bypass'] = 1
target.write_text(json.dumps(profile, ensure_ascii=False, indent=2) + '\n')
print(target)

"""Original four-voice arbitration, scheduler timing, and overlap PCM values."""
from pathlib import Path
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools/legacy_assets'))
from pal3_combo_audio import mix_cues, pcm_samples, sample_offset
from pack_audio import AUDIO_HEADER, encode_audio_pcm, decode_ima_adpcm


class ComboAudioTests(unittest.TestCase):
    def test_timing_overlap_and_no_task_end_cutoff(self):
        pcm, report = mix_cues([[0,'a'],[2,'b']], {'a':[100]*5,'b':[200]*4},
            sample_rate=30,fps=30,minimum_samples=3)
        self.assertEqual(list(pcm_samples(pcm)),[100,100,300,300,300,200])
        self.assertEqual(report['maximum_simultaneous_voices'],2)
        self.assertEqual(sample_offset(1,11025,30),368)
        self.assertEqual(sample_offset(2,11025,30),735)

    def test_same_frame_duplicates_are_distinct_voices(self):
        pcm, report = mix_cues([[0,'a'],[0,'a']],{'a':[123]*3},sample_rate=30)
        self.assertEqual(list(pcm_samples(pcm)),[246]*3)
        self.assertEqual([c['channel'] for c in report['cues']],[0,1])

    def test_fifth_voice_replaces_oldest_attachment(self):
        cues=[[i,name] for i,name in enumerate('abcde')]
        pcm, report=mix_cues(cues,{n:[i+1]*10 for i,n in enumerate('abcde')},sample_rate=30)
        self.assertEqual(list(pcm_samples(pcm))[:5],[1,3,6,10,14])
        self.assertEqual(report['cues'][0]['end'],4)
        self.assertEqual(report['cues'][0]['stop_reason'],'four-voice-oldest-attachment')
        self.assertEqual(report['maximum_simultaneous_voices'],4)

    def test_completed_channel_precedes_older_playing_channel(self):
        cues=[[0,n] for n in 'abcd']+[[2,'e']]
        _, report=mix_cues(cues,{'a':[1]*10,'b':[2],'c':[3]*10,'d':[4]*10,'e':[5]*10},sample_rate=30)
        self.assertEqual(report['cues'][-1]['channel'],1)
        self.assertEqual(report['cues'][0]['end'],10)

    def test_replay_keeps_attachment_age(self):
        cues=[[0,n] for n in 'abcd']+[[2,'a'],[3,'e']]
        _, report=mix_cues(cues,{'a':[1]*2,'b':[2]*10,'c':[3]*10,'d':[4]*10,'e':[5]*10},sample_rate=30)
        self.assertEqual(report['cues'][4]['attachment'],1)
        self.assertEqual(report['cues'][4]['end'],3)
        self.assertEqual(report['cues'][5]['channel'],0)

    def test_pcm_saturation_and_encoding(self):
        pcm, report=mix_cues([[0,'a'],[0,'b']],{'a':[30000,-30000],'b':[30000,-30000]},sample_rate=30)
        self.assertEqual(list(pcm_samples(pcm)),[32767,-32768])
        self.assertEqual(report['clipped_samples'],2)
        packed=encode_audio_pcm(pcm)
        header=AUDIO_HEADER.unpack_from(packed)
        self.assertEqual(header[0],b'P3W\0')
        self.assertEqual(header[6],2)
        self.assertEqual(header[8],0)
        self.assertEqual(len(decode_ima_adpcm(packed[AUDIO_HEADER.size:],2)),4)

    def test_more_than_32_resource_nodes_remain_bounded(self):
        cues=[[i,f'n{i}'] for i in range(40)]
        _, report=mix_cues(cues,{f'n{i}':[1]*100 for i in range(40)},sample_rate=30)
        self.assertEqual(report['maximum_simultaneous_voices'],4)
        self.assertEqual(len(report['cues']),40)

    def test_invalid_inputs_fail_without_silent_omission(self):
        for cues,sources in [([[0,'missing']],{}),([[-1,'a']],{'a':[1]}),
            ([[0,'../a']],{'../a':[1]}),([[1,'a'],[0,'a']],{'a':[1]}),
            ([[0,'a']],{'a':[]}),([[0.5,'a']],{'a':[1]}),([[0,'a',1]],{'a':[1]})]:
            with self.assertRaises(ValueError):mix_cues(cues,sources)
        with self.assertRaises(ValueError):pcm_samples(b'\0')


if __name__ == '__main__':unittest.main()

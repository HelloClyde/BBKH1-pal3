"""Sample retail CBStageCam code offline; no executable code enters a pack."""
from __future__ import annotations

import configparser
import math
import struct
from pathlib import Path
from pal3_original_effect_cpu import OriginalEffectCPU
from pal3_original_control import create_control,advance_control

CAMERA_DATABASE_BYTES = 430000
CAMERA_COMMAND_BYTES = 204
CAMERA_GROUP_OFFSET = 410000
CAMERA_GROUP_COUNT = 100


def _ini_text(data:bytes)->str:
    # Research copies may be explicitly transcoded to UTF-8; retail is GBK.
    try:return data.decode('utf-8-sig')
    except UnicodeDecodeError:return data.decode('gbk')


def read_initial_positions(combat_ini: bytes) -> tuple[tuple[float,float,float],...]:
    config=configparser.ConfigParser(interpolation=None,inline_comment_prefixes=(';',))
    config.read_string(_ini_text(combat_ini))
    return tuple((config.getfloat('RolePos',f'Role{i}-x'),0.,
                  config.getfloat('RolePos',f'Role{i}-z')) for i in range(11))


def read_initial_camera(camera_ini: bytes) -> tuple[float,...]:
    config=configparser.ConfigParser(interpolation=None,inline_comment_prefixes=(';',))
    config.read_string(_ini_text(camera_ini))
    return tuple(config.getfloat('DefaultCam0',field) for field in ('x','y','z','yaw','pitch','roll'))


class OriginalCameraSampler:
    """Execute retail camera/quake schedulers and camera math, including curves.

    Camera patches skip GPU matrix upload (0x41C630) and mouse/debug-plane
    projection after the transform update. Camera
    coordinates, interpolation, orbit/look-at, angles and basis vectors are
    computed by the original code. A private effect-state object supplies the
    unrelated pause flag accessor. Clocks/actor positions are explicit inputs.
    """
    def __init__(self,runtime_image:Path,gbengine_dll:Path,flexcam:bytes,
                 initial_positions,initial_camera,*,cpu=None,stage=None,clock=None,actors=None):
        if len(flexcam)!=CAMERA_DATABASE_BYTES:raise ValueError('unexpected flexcam layout')
        self.cpu=cpu or OriginalEffectCPU(runtime_image,gbengine_dll)
        self.database=flexcam;self.initial_positions=tuple(initial_positions)
        self.initial_camera=tuple(initial_camera)
        c=self.cpu
        self.manager=c.alloc(0x70000);self.stage=stage or c.alloc(0x400)
        self.clock=clock or c.alloc(0x100);self.camera=c.alloc(0x1000)
        self.target=c.alloc(0x400);self.effect_state=c.alloc(0x100)
        self.actors=tuple(actors) if actors is not None else tuple(c.alloc(0x1c00) for _ in range(11))
        if cpu is not None:
            image=Path(runtime_image).read_bytes()
            for address in (0x505770,0x505800):c.write(address,image[address-0x400000:address-0x400000+16])
        c.patch_return(0x41c630,4)  # GPU upload, not camera interpolation/math.
        # After playback/quake, Update computes mouse picking and debug planes
        # via the live D3D viewport. They do not change the camera transform.
        c.write(0x5055a1,b'\xe9'+struct.pack('<i',0x50575c-0x5055a1-5))
        c.intercept(0x4c6410,lambda vm:vm.return_from_hook(self.effect_state))
        self.system=c.alloc(0x40)
        c.put_u32(self.system+4,self.clock)
        c.put_u32(self.clock+0x14,self.stage);c.put_u32(self.stage+0x10,self.manager)
        c.write(0x1895561,b'\x01')
        self.controls=[]
        self.pending_controls=[]
        self.reset()

    def reset(self,selected_enemy:int=0):
        if not 0<=selected_enemy<6:raise ValueError('invalid selected enemy')
        self.selected_enemy=selected_enemy
        c=self.cpu;m=self.manager
        c.write(m,bytes(0x70000));c.write(m,self.database)
        c.put_u32(m+0x68fb0,self.stage);c.put_u32(m+0x68fb4,self.camera)
        c.put_u32(self.stage,self.clock);c.put_u32(self.stage+0x14,self.target)
        for index,actor in enumerate(self.actors):c.put_u32(self.stage+0x18+index*4,actor)
        self.set_positions(self.initial_positions)
        self.set_clock(0.,0.)
        x,y,z,yaw,pitch,roll=self.initial_camera
        c.call(0x41ca30,self.camera,[yaw,pitch,roll,x,y,z])
        c.put_u32(m+0x68fd0,0xffffffff);c.put_u32(m+0x68fd4,0xffffffff)
        c.write(m+0x68fbc,b'\0');self.started=False
        self.controls=[]
        self.pending_controls=[];self.step_index=0
        self.previous_game=0.;self.previous_real=0.

    def configure_effects(self,combo,database):
        self.controls=[]
        self.pending_controls=[track for track in combo['tracks'] if track['class_name'] in ('camera','quake')]
        self.effect_database=database
        self.started=True

    def set_positions(self,positions):
        if len(positions)!=11:raise ValueError('camera needs all 11 original role slots')
        for actor,position in zip(self.actors,positions):
            if len(position)!=3 or not all(math.isfinite(float(v)) for v in position):
                raise ValueError('invalid camera role anchor')
            self.cpu.write(actor+0x19b8,struct.pack('<3f',*position))
        self.cpu.write(self.target+0x384,struct.pack('<3f',*positions[5+self.selected_enemy]))

    def set_clock(self,game_seconds:float,real_seconds:float|None=None):
        self.cpu.put_f32(self.clock+0x50,float(game_seconds))
        self.cpu.put_f32(self.clock+0x68,float(game_seconds if real_seconds is None else real_seconds))

    def begin(self,group:int):
        if not 0<=group<CAMERA_GROUP_COUNT:raise ValueError('invalid camera group')
        ids=struct.unpack_from('<50i',self.database,CAMERA_GROUP_OFFSET+group*200)
        if ids[0]<0:raise ValueError('empty camera group')
        if self.cpu.call(0x505770,self.manager,[group])&255!=1:
            raise ValueError('retail camera group did not start')
        self.started=True

    def step(self,game_seconds:float,positions=None,real_seconds:float|None=None):
        real_seconds=game_seconds if real_seconds is None else real_seconds
        if positions is not None:self.set_positions(positions)
        self.set_clock(game_seconds,real_seconds)
        c=self.cpu
        c.write(self.clock+0x40,struct.pack('<d',max(0.,game_seconds-self.previous_game)))
        c.write(self.clock+0x58,struct.pack('<d',max(0.,real_seconds-self.previous_real)))
        remaining=[]
        for track in self.pending_controls:
            if self.step_index>=track.get('created_tick',0):
                self.controls.append((create_control(c,track,self.effect_database,self.system),
                                      track.get('first_update_tick',0)))
            else:remaining.append(track)
        self.pending_controls=remaining
        for control,first_update in self.controls:
            if self.step_index>=first_update:advance_control(c,control,game_seconds)
        if self.started:self.cpu.call(0x5054f0,self.manager)
        self.previous_game=game_seconds;self.previous_real=real_seconds
        self.step_index+=1
        # Rebuild just the original vectors from the resulting transform;
        # this pure x87 routine has no graphics calls and includes roll.
        self.cpu.call(0x41c710,self.camera,[0])
        c=self.cpu;p=self.camera
        eye=struct.unpack('<3f',c.read(p+0x1ec,12))
        basis=(struct.unpack('<3f',c.read(p+0x210,12))+
               struct.unpack('<3f',c.read(p+0x204,12))+
               struct.unpack('<3f',c.read(p+0x1f8,12)))
        angles=(c.f32(p+0x1c8),c.f32(p+0x1c4),c.f32(p+0x1d0))
        if not all(math.isfinite(v) for v in (*eye,*basis,*angles)):
            raise ValueError('non-finite original camera output')
        return eye,basis,angles


if __name__=='__main__':
    import argparse,json
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--research',type=Path,required=True)
    p.add_argument('--engine',type=Path,required=True)
    args=p.parse_args();r=args.research
    sampler=OriginalCameraSampler(r/'pal3-full-runtime.bin',args.engine,
        (r/'flexcam.dat').read_bytes(),read_initial_positions((r/'combat.ini').read_bytes()),
        read_initial_camera((r/'cbcam.ini').read_bytes()))
    sampler.begin(70)
    samples=[]
    for frame in range(61):
        eye,basis,angles=sampler.step(frame/30.)
        if frame%15==0:samples.append({'frame':frame,'eye':eye,'basis':basis,'angles':angles})
    print(json.dumps(samples,indent=2))

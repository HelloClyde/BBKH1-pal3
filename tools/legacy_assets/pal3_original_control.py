"""Construct retail non-drawing controllers and execute their task scheduler."""
from pal3_flex_effect import _TASK_FLOATS

FUNCTIONS={
    'time':(0x4d4ea0,0x4d51b0,0x4d4fc0),
    'camera':(0x4c3450,0x4c3770,0x4c3570),
    'quake':(0x4d3280,0x4d33b0,0x4c29a0),
}


def create_control(cpu,track,database,system):
    constructor,add_task,update=FUNCTIONS[track['class_name']]
    obj=cpu.alloc(0x100);typ=cpu.alloc(280)
    index=track['effect']['index']
    cpu.write(typ,database[index*280:(index+1)*280])
    cpu.call(constructor,obj)
    cpu.put_u32(obj+4,system)
    cpu.call(0x4c0650,obj,[typ])
    cpu.call(0x4d33a0,obj,[typ,*map(float,track['offset'])])
    for task in track['tasks']:
        pointer=cpu.alloc(124)
        cpu.write(pointer,_TASK_FLOATS.pack(*task['values'],task['required_loops'],
            task['create_time_slot'],1,task['create_new'],task['modify_last'],
            task['y_stretch_speed'],*task['reserved']))
        cpu.call(add_task,obj,[pointer])
    offset=0. if track.get('update_time_mode')=='absolute_game_seconds' else float(track['offset_seconds'])
    return obj,update,offset


def advance_control(cpu,control,game_seconds):
    obj,update,offset=control
    if game_seconds+1e-7>=offset:
        cpu.call(update,obj,[float(max(0.,game_seconds-offset))])

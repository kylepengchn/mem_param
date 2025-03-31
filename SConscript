from building import *

cwd = GetCurrentDir()
path = [cwd]
src  = Glob('*.c')
 
group = DefineGroup('mem_param', src, depend = [''], CPPPATH = path)

Return('group')
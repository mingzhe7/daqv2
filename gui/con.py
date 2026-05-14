import os
os.environ['EPICS_PVA_ADDR_LIST'] = '10.1.53.220'
os.environ['EPICS_PVA_AUTO_ADDR_LIST'] = 'NO'

from p4p.client.thread import Context
ctx = Context('pva', nt=False)  # nt=False 可以看到更详细的结构
print(ctx.get('TPX4:Control', timeout=5.0))

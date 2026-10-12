# Correct-argument end-to-end scenario through the bridge (approval flow included). Run from repo root with the Editor open.
# Prints PASS/FAIL per step; a failed early step cascades. Used by the lead agent when consolidating.
import json,time,urllib.request,urllib.error,uuid
b=json.load(open('Saved/MotionSmithNexus/bridge.json'))
def api(path,body=None):
    r=urllib.request.Request(b['url']+path,data=None if body is None else json.dumps(body).encode(),headers={'Authorization':'Bearer '+b['token'],'Content-Type':'application/json'},method='GET' if body is None else 'POST')
    try: return json.load(urllib.request.urlopen(r,timeout=60))
    except urllib.error.HTTPError as e: return {'http_error':e.code,**json.loads(e.read() or b'{}')}
results=[]
def call(tool,args,expect=True,show=''):
    c=api('/v1/editor/calls',{'tool':tool,'arguments':args})
    if 'id' not in c:
        expected_rejection=not expect and c.get('http_error')==400 and c.get('error')=='Content path is outside the allowed project paths'
        results.append((tool+show,'PASS' if expected_rejection else 'FAIL','submit: '+str(c))); return None
    prev=None
    if c['status']=='waiting_approval':
        for _ in range(50):
            a=[x for x in api('/v1/editor/approvals')['approvals'] if x['id']==c['id']]
            if a and a[0].get('preview') is not None: prev=a[0]['preview']; break
            time.sleep(0.1)
        api('/v1/editor/calls/'+c['id']+'/approve',{})
    for _ in range(600):
        g=api('/v1/editor/calls/'+c['id'])
        if g.get('status') in('completed','failed'): break
        time.sleep(0.1)
    ok=(g['status']=='completed')==expect
    r=g.get('result') or {}
    msg=(r.get('summary') or r.get('error') or '')[:110]
    pv=''
    if prev is not None: pv=' [preview:'+('changes=%d'%len((prev.get('data') or {}).get('changes',[])) if prev.get('success') else 'ERR '+str(prev.get('error'))[:40])+']'
    results.append((tool+show,'PASS' if ok else 'FAIL',msg+pv)); return r.get('data')
suffix=uuid.uuid4().hex[:8]
S='/Game/NexusTests/LS_E2E_'+suffix
call('create_level_sequence',{'sequence_path':S,'fps':30,'start_frame':0,'end_frame':150})
call('spawn_actor',{'class_path':'/Script/Engine.StaticMeshActor','asset_path':'/Engine/BasicShapes/Sphere','label':'E2E_Ball_'+suffix,'location':{'x':0,'y':300,'z':100}})
call('rename_actor',{'actor':'E2E_Ball_'+suffix,'new_label':'E2E_Bouncer_'+suffix})
call('set_actor_property',{'actor':'E2E_Bouncer_'+suffix,'property_name':'bHidden','value':False})
call('spawn_actor',{'class_path':'/Script/Engine.StaticMeshActor','asset_path':'/Engine/BasicShapes/Cube','label':'E2E_Child_'+suffix,'location':{'x':0,'y':300,'z':200}})
call('attach_actor',{'actor':'E2E_Child_'+suffix,'parent_actor':'E2E_Bouncer_'+suffix,'keep_world_transform':True})
call('bind_actor_to_sequence',{'sequence_path':S,'actor':'E2E_Bouncer_'+suffix})
call('set_keyframes',{'sequence_path':S,'binding':'E2E_Bouncer_'+suffix,'interpolation':'auto','keyframes':[{'frame':0,'location':{'z':100}},{'frame':30,'location':{'z':400}},{'frame':60,'location':{'z':100}}]})
call('add_transform_keyframe',{'sequence_path':S,'binding':'E2E_Bouncer_'+suffix,'frame':90,'location':{'z':400}})
d=call('get_sequence_keys',{'sequence_path':S,'binding':'E2E_Bouncer_'+suffix})
call('add_camera',{'camera_name':'E2E_Cam_'+suffix,'sequence_path':S,'location':{'x':-600,'y':300,'z':250},'rotation':{'pitch':-10,'yaw':0,'roll':0},'focal_length':35,'bind_to_sequence':True})
call('add_camera_cut',{'sequence_path':S,'binding':'E2E_Cam_'+suffix,'start_frame':0,'end_frame':150})
call('set_playback_range',{'sequence_path':S,'start_frame':0,'end_frame':120})
call('get_sequence_summary',{'sequence_path':S})
call('save_assets',{'packages':[S]})
call('duplicate_asset',{'source_path':S,'destination_path':S+'_Copy'})
call('rename_asset',{'source_path':S+'_Copy','destination_path':S+'_Renamed'})
call('search_assets',{'path':'/Game/NexusTests'})
call('get_actor_properties',{'actor':'E2E_Bouncer_'+suffix,'limit':5})
call('get_dirty_packages',{'filter_prefix':'/Game/NexusTests'})
# negative: invalid input must fail and change nothing
call('set_actor_transform',{'actor':'NoSuchActor','location':{'x':1}},expect=False,show=' (neg)')
call('set_keyframes',{'sequence_path':S,'binding':'NoSuchActor','keyframes':[{'frame':1,'location':{'z':1}}]},expect=False,show=' (neg)')
call('create_level_sequence',{'sequence_path':'not a path'},expect=False,show=' (neg)')
call('set_actor_property',{'actor':'E2E_Bouncer_'+suffix,'property_name':'NoSuchProperty','value':1},expect=False,show=' (neg)')
for r in results: print('%-34s %s  %s'%r)
print('keys:',json.dumps(d)[:300] if d else d)
print('PASS',sum(r[1]=='PASS' for r in results),'/',len(results))

if any(r[1]!='PASS' for r in results): raise SystemExit(1)

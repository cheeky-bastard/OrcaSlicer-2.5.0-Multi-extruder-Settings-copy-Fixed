import base64
import gzip
import hashlib
import json
import os
import pathlib
import subprocess
import tempfile

root=pathlib.Path.cwd()
control=root/'control'
source=root/'source'
config=control/'.github/bootstrap'
m=json.loads((config/'manifest.json').read_text())
expected='13535a456608ab1af4f786a0748153879092b8fa'
assert m['audited_tree']==expected

def git(folder,*args,data=None,env=None):
    return subprocess.run(['git','-C',str(folder),*args],input=data,stdout=subprocess.PIPE,stderr=subprocess.PIPE,check=True,env=env).stdout

assert git(source,'rev-parse','HEAD').decode().strip()==m['base_commit']
assert git(source,'write-tree').decode().strip()==m['base_tree']
compressed=b''.join(base64.b64decode((config/name).read_bytes().strip(),validate=True) for name in m['parts'])
assert hashlib.sha256(compressed).hexdigest()==m['compressed_sha256']
patch=gzip.decompress(compressed)
assert len(patch)==m['patch_bytes']
assert hashlib.sha256(patch).hexdigest()==m['patch_sha256']
with tempfile.TemporaryDirectory(dir=os.environ['RUNNER_TEMP']) as temporary:
    temporary=pathlib.Path(temporary)
    patch_file=temporary/'source.patch'
    patch_file.write_bytes(patch)
    git(source,'apply','--cached','--binary','--unidiff-zero',str(patch_file))
    math=(config/'math.cpp').read_bytes()
    math_sha=git(source,'hash-object','-w','--stdin',data=math).decode().strip()
    assert math_sha==m['math_blob']
    git(source,'update-index','--cacheinfo','100644,'+math_sha+',deps_src/mcut/source/math.cpp')
    assert git(source,'write-tree').decode().strip()==expected
    bootstrap_path='.github/workflows/import-source.yml'
    bootstrap_sha=git(control,'rev-parse','HEAD:'+bootstrap_path).decode().strip()
    workflows=['.github/workflows/build-installers.yml','.github/workflows/security.yml']
    workflow_shas={name:git(source,'rev-parse',':'+name).decode().strip() for name in workflows}
    # Transfer only the verified final tree, preserving exact blob bytes and modes.
    packer=subprocess.Popen(['git','-C',str(source),'pack-objects','--stdout','--revs'],stdin=subprocess.PIPE,stdout=subprocess.PIPE)
    packer.stdin.write((expected+'\n').encode())
    packer.stdin.close()
    receiver=subprocess.run(['git','-C',str(control),'index-pack','--stdin'],stdin=packer.stdout,stdout=subprocess.PIPE,check=True)
    packer.stdout.close()
    assert packer.wait()==0
    git(control,'read-tree',expected)
    assert git(control,'write-tree').decode().strip()==expected
    for name in workflows: git(control,'update-index','--force-remove',name)
    git(control,'update-index','--add','--cacheinfo','100644,'+bootstrap_sha+','+bootstrap_path)
    staged=git(control,'write-tree').decode().strip()
    verify_env=dict(os.environ,GIT_INDEX_FILE=str(temporary/'verify.index'))
    git(control,'read-tree',staged,env=verify_env)
    git(control,'update-index','--force-remove',bootstrap_path,env=verify_env)
    for name,sha in workflow_shas.items():
        git(control,'update-index','--add','--cacheinfo','100644,'+sha+','+name,env=verify_env)
    assert git(control,'write-tree',env=verify_env).decode().strip()==expected
    git(control,'config','user.name','github-actions[bot]')
    git(control,'config','user.email','41898282+github-actions[bot]@users.noreply.github.com')
    git(control,'commit','-m','Import verified OrcaSlicer Nonplanar source')
    commit=git(control,'rev-parse','HEAD').decode().strip()
    with open(os.environ['GITHUB_STEP_SUMMARY'],'a') as summary:
        summary.write('Verified source tree: '+expected+'\n\nImport commit: '+commit+'\n')
    print('Verified all source files against audited tree '+expected)

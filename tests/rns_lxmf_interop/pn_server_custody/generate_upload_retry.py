"""Extract the actual shared Adapter queue boundary without editing its body."""
from pathlib import Path
import hashlib,json,sys
repo,build=map(Path,sys.argv[1:])
path=repo/'platform/esp/arduino_common/src/chat/infra/lxmf/lxmf_adapter.cpp'
raw=path.read_bytes()
source=raw.decode('utf-8')
first='bool LxmfAdapter::queueReadyPropagationUpload('
last='void LxmfAdapter::processPropagationClient()'
assert source.count(first)==source.count(last)==1
actual=source[source.index(first):source.index(last,source.index(first))]
(build/'upload_queue_actual.inc').write_text(actual)
(build/'upload_retry_extraction.json').write_text(json.dumps({
 'source':path.relative_to(repo).as_posix(),'source_sha256':hashlib.sha256(raw).hexdigest(),
 'first':first,'last':last,'extracted_sha256':hashlib.sha256(actual.encode()).hexdigest(),
 'ports':'Explicit prepare/open Link availability and deferred-carrier capture only. Queue production body is unchanged.'},indent=2))

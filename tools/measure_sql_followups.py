#!/usr/bin/env python3
"""SQL003/004 alternatives on a disposable copy, using the shipped SQLite DLL."""
import json
from pathlib import Path
import sqlite3
import statistics
import time
from audit_sql import DB, version
ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT/'specs/047-search-ocr-lemma-followups/sql-alternatives.json'
COPY = ROOT/'build/sql-audit/sql047-alternatives.db3'
if COPY.exists():
    raise SystemExit('Refusing to replace existing measurement copy: '+str(COPY))
a=sqlite3.connect((ROOT/'build/sql-audit/full.db3').as_uri()+'?mode=ro',uri=True)
b=sqlite3.connect(COPY); a.backup(b); b.close(); a.close()
db=DB(COPY,True)
def size():
    return db.query('SELECT (page_count-freelist_count)*page_size FROM pragma_page_count(),pragma_freelist_count(),pragma_page_size()')[0][0]
def measure(sql,args):
    times=[]
    for _ in range(5):
        t=time.perf_counter(); rows=db.query(sql,args); times.append((time.perf_counter()-t)*1000)
    return {'p50_ms':statistics.median(times),'max_ms':max(times),'rows':len(rows)},rows
out={'sqlite':version().decode(),'cache':'OS cache not cleared; Python marshalling included','families':{}}
for column,cat,index,patterns in [
    ('reading','AuditReadings','idx_tatoeba_indices_reading',['\u305f\u3079%','%\u305f\u3079%','a%','audit-absent%']),
    ('plain_form','AuditPlainForms','idx_tatoeba_indices_plain',['\u98df%','%\u98df%','a%','audit-absent%']),
    ('gloss','AuditGlosses','idx_gloss_lang_gloss',['comput%','a%','%computer%','audit-absent%'])]:
    gloss=column=='gloss'
    order='gloss COLLATE BINARY,rowid' if gloss else 'TatoebaID'
    source='GLOSS' if gloss else 'TatoebaIndices'
    output='entry_id' if gloss else 'TatoebaID'
    guard='g_lang=?2' if gloss else 'good_example IN (0,1)'
    scan=f'SELECT {output} FROM {source} WHERE {column} LIKE ?1 AND {guard} ORDER BY {order}'
    before=size(); t=time.perf_counter()
    db.query(f'CREATE TABLE {cat}('+('lang TEXT,' if gloss else '')+'value TEXT PRIMARY KEY) WITHOUT ROWID' if not gloss else f'CREATE TABLE {cat}(lang TEXT,value TEXT,PRIMARY KEY(lang,value)) WITHOUT ROWID')
    db.query(f'INSERT OR IGNORE INTO {cat} SELECT '+('g_lang,' if gloss else '')+f'{column} FROM {source} WHERE {column} IS NOT NULL'+(' AND g_lang IS NOT NULL' if gloss else '')+' GROUP BY '+('g_lang,' if gloss else '')+column)
    db.query(f'CREATE INDEX {cat}_like ON {cat}('+('lang,' if gloss else '')+'value COLLATE NOCASE)')
    build=(time.perf_counter()-t)*1000; delta=size()-before
    indexed=f'SELECT {output} FROM {source} INDEXED BY {index} WHERE {column} IN (SELECT value FROM {cat} WHERE value LIKE ?1'+(' AND lang=?2' if gloss else '')+f') AND {guard} ORDER BY {order}'
    result={'catalogue_build_ms':build,'catalogue_active_bytes':delta,'distinct':db.query(f'SELECT COUNT(*) FROM {cat}')[0][0],'requests':{}}
    for pattern in patterns:
        pattern=pattern.encode().decode('unicode_escape') if '\\u' in pattern else pattern
        args=(pattern,'eng') if gloss else (pattern,)
        s,r=measure(scan,args); c,v=measure(indexed,args); assert r==v,(column,pattern)
        result['requests'][pattern]={'scan':s,'catalogue':c,'ordered_parity':True,'catalogue_plan':db.query('EXPLAIN QUERY PLAN '+indexed,args)}
    db.query(f'DROP TABLE {cat}')
    before=size();t=time.perf_counter()
    db.query(f'CREATE INDEX AuditCover ON {source}('+('g_lang,gloss COLLATE NOCASE,entry_id' if gloss else column+' COLLATE NOCASE,good_example,TatoebaID')+')')
    result['covering_build_ms']=(time.perf_counter()-t)*1000;result['covering_active_bytes']=size()-before
    for pattern in patterns:
        pattern=pattern.encode().decode('unicode_escape') if '\\u' in pattern else pattern
        args=(pattern,'eng') if gloss else (pattern,)
        m,v=measure(scan.replace('FROM '+source,'FROM '+source+' INDEXED BY AuditCover'),args)
        r=db.query(scan,args);assert r==v
        result['requests'][pattern]['covering']=m
    db.query('DROP INDEX AuditCover');out['families'][column]=result
    print(column,'catalogue bytes',delta,'cover bytes',result['covering_active_bytes'],flush=True)
OUT.write_text(json.dumps(out,indent=2,ensure_ascii=True)+'\n',encoding='utf-8')
db.close()

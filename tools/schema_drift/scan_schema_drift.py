#!/usr/bin/env python3
# tools/schema_drift/scan_schema_drift.py — X-AG-01 mechanical drift gate.
#
# Compares, per SpatialTool implementation class, the property keys the
# hand-written inputSchema() DECLARES with the top-level input keys
# execute() actually READS. The surface snapshots cannot see this drift:
# they lock projections of the same schema source, while an implementation
# reading undeclared keys is invisible to them.
#
# Coverage: every .cpp under src/agent that defines classes with both an
# inputSchema() and an execute() — out-of-line definitions (Class::method)
# and inline ones (methods inside the class body, the cartography family
# idiom) alike.
#
# Method: brace-matched extraction. Keys are string literals in the
# documented read/declare idioms:
#   declare: props["key"]   schema["properties"]["key"]
#   read:    input["key"]   input.isMember("key")   input.get("key",
#            <jsonio helper>(input, "key")
# Known blind spots (documented, accepted): reads in free-function helpers
# called from execute are attributed to no class; keys read through a copy
# or alias of input are invisible. Both err toward missing violations, so
# the gate is necessary but not sufficient — it never cries wolf.
#
# Exit 0 = no violations. Exit 1 = drift violations found.

import re
import subprocess
import sys
from pathlib import Path

REPO = Path( subprocess.check_output(
    ['git', 'rev-parse', '--show-toplevel'], text=True ).strip() )

READ_PATTERNS = [
    re.compile( r'\binput\s*\[\s*"([^"]+)"\s*\]' ),
    re.compile( r'\binput\.isMember\(\s*"([^"]+)"' ),
    re.compile( r'\binput\.get\(\s*"([^"]+)"' ),
    re.compile( r'\b\w*(?:stringOr|boolOr|intOr|doubleOr|requireStringField)\(\s*input\s*,\s*"([^"]+)"' ),
]
EXEMPT_PATTERN = re.compile( r'schema-drift-exempt\s*:\s*([^\n—]+)' )

DECLARE_PATTERNS = [
    re.compile( r'\bprops\s*\[\s*"([^"]+)"\s*\]' ),
    re.compile( r'\bschema\s*\[\s*"properties"\s*\]\s*\[\s*"([^"]+)"\s*\]' ),
    # schemaForObject( { { "key", "type" }, ... } ) — helper-built schemas;
    # the key is the first element of a {key, json-type} brace pair.
    re.compile( r'\{\s*"([^"]+)"\s*,\s*"(?:string|integer|number|boolean|array|object)"\s*\}' ),
    # stringProperty( props, "key", ... ) — props-first property helpers.
    re.compile( r'\b\w*[Pp]ropert\w*\(\s*props\s*,\s*"([^"]+)"' ),
    # addString( "key", "desc" ) — props-capturing lambda helpers; inside an
    # inputSchema body a two-string call is a property declaration.
    re.compile( r'\badd\w*\(\s*"([^"]+)"\s*,\s*"' ),
]

def strip_comments( text ):
    text = re.sub( r'//[^\n]*', '', text )
    text = re.sub( r'/\*.*?\*/', '', text, flags=re.S )
    return text

def brace_body( text, open_brace ):
    """text[open_brace] must be '{'; return body including braces."""
    depth = 0
    i = open_brace
    while i < len( text ):
        c = text[i]
        if c == '{':
            depth += 1
        elif c == '}':
            depth -= 1
            if depth == 0:
                return text[open_brace:i + 1], i + 1
        i += 1
    return text[open_brace:], len( text )

def outofline_bodies( text, method ):
    """Yield (classname, body) for Class::method { ... } definitions."""
    anchor = re.compile(
        r'(?:^|\n)[\w:<>,\s\*&~]*?\b(\w+)::' + method + r'\s*\([^;{}]*?\)\s*(?:const)?\s*(?:noexcept)?\s*(?:override)?\s*\{' )
    for m in anchor.finditer( text ):
        body, _ = brace_body( text, m.end() - 1 )
        yield m.group( 1 ), body

def inline_bodies( text, method ):
    """Yield (classname, body) for methods defined INSIDE class bodies."""
    for cls in re.finditer( r'\bclass\s+(\w+)[^{;]*?\{', text ):
        name = cls.group( 1 )
        body, _ = brace_body( text, cls.end() - 1 )
        # Methods inside: <ret> method( params ) const override { ... }
        inner = re.compile(
            r'\b' + method + r'\s*\([^;{}]*?\)\s*(?:const)?\s*(?:noexcept)?\s*(?:override)?\s*\{' )
        for m in inner.finditer( body ):
            mbody, _ = brace_body( body, m.end() - 1 )
            yield name, mbody

def scan_file( path ):
    text = strip_comments( path.read_text( encoding='utf-8', errors='replace' ) )
    schemas = {}
    reads = {}
    for cls, body in list( outofline_bodies( text, 'inputSchema' ) ) + list( inline_bodies( text, 'inputSchema' ) ):
        keys = schemas.setdefault( cls, set() )
        for pat in DECLARE_PATTERNS:
            keys.update( pat.findall( body ) )
    for cls, body in list( outofline_bodies( text, 'execute' ) ) + list( inline_bodies( text, 'execute' ) ):
        keys = reads.setdefault( cls, set() )
        for pat in READ_PATTERNS:
            keys.update( pat.findall( body ) )
    return schemas, reads

def main():
    scan_root = REPO / 'src/agent'
    violations = []
    analyzed = 0
    files_with_tools = 0
    for path in sorted( scan_root.rglob( '*.cpp' ) ):
        schemas, reads = scan_file( path )
        classes = sorted( set( schemas ) | set( reads ) )
        classes = [ c for c in classes if schemas.get( c ) or reads.get( c ) ]
        if classes:
            files_with_tools += 1
        # Deliberate asymmetries are self-documenting in source: a class or
        # file carrying `schema-drift-exempt: key1, key2 — justification`
        # subtracts exactly those keys. Host-injected authority fields are
        # the canonical case — the schema must not invite the agent to claim
        # them, yet the implementation reads them from the host envelope.
        # The marker is a comment, so it must be read BEFORE stripping.
        exempt = set()
        raw_text = path.read_text( encoding='utf-8', errors='replace' )
        for em in EXEMPT_PATTERN.finditer( raw_text ):
            exempt.update( k.strip() for k in em.group( 1 ).split( ',' ) if k.strip() )
        for cls in classes:
            declared = schemas.get( cls, set() )
            read = reads.get( cls, set() )
            analyzed += 1
            undeclared = sorted( read - declared - exempt )
            if undeclared:
                violations.append(
                    f'{path.relative_to(REPO)}::{cls} reads undeclared keys: {undeclared}' )
    print( f'analyzed {analyzed} tool classes across {files_with_tools} files' )
    if violations:
        print( 'DRIFT VIOLATIONS:' )
        for v in violations:
            print( '  ' + v )
        return 1
    print( 'no schema<->execute drift detected' )
    return 0

if __name__ == '__main__':
    sys.exit( main() )

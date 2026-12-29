" Vim syntax file for arbo files. The rules are in libs/arbo/README.md.
"
" To use it, run these commands in the top directory of ilaro:
"
"	mkdir -p ~/.vim/pack/ilaro/start
"	ln -s "$PWD/libs/arbo/vim" ~/.vim/pack/ilaro/start/arbo

if exists("b:current_syntax")
	finish
endif

" When two items match at the same place, Vim takes the later one. So in each
" part, the errors come first: they are the text that no other item matches.

" In words, and in the expressions of `if` and `elif`.
syn match arboError /"\|\${/
syn match arboErrorExpr /\h\w*\|\S/ contained
syn match arboErrorString /\\\|\${/ contained
syn match arboLookup /\${\.\=\^*\%(\w\+\|\*\{1,2}\)\%(\.\^*\%(\w\+\|\*\{1,2}\)\)*}/
syn region arboString start=/"/ skip=/\\./ end=/"/ oneline contains=arboErrorString,arboEscape,arboLookup
syn match arboEscape /\\\%([nrt]\|[^0-9A-Za-z]\)/ contained
syn match arboNumber /-\=\%(0[xX]\x\+\|\d\+\)/ contained
syn match arboOperator /[=!<>]=\|[<>!()]\|&&\|||\|\%(eq\|ne\)\h\@!\|defined\%(\s*\${\)\@=/ contained

" The start of a line tells what the line is.
syn match arboError /^\s*\zs\S.*/
syn match arboName /^\s*\zs\w\+\%(\.\w\+\)*\ze\%(\s\|{\s*$\|$\)/
syn match arboBrace /^\s*\zs}/ nextgroup=arboErrorEnd skipwhite
syn match arboError /^\s*\zs\%(elseif\|elsif\|include\)\%(\w\|\.\)\@!.*/
syn match arboKeyword /^\s*\zsinclude\ze\%(\s\|$\)/ nextgroup=arboErrorEnd,arboPath skipwhite
syn match arboKeyword /^\s*\zs\%(if\|elif\)\%(\w\|\.\)\@!/ nextgroup=arboExpr
syn match arboKeyword /^\s*\zs\%(else\|endif\)\%(\w\|\.\)\@!/ nextgroup=arboErrorEnd skipwhite
syn match arboText /^\s*\zs|.*/ contains=@Spell
syn match arboComment /^\s*\zs#.*/ contains=arboTodo,@Spell

" The rest of these lines.
syn match arboExpr /.*/ contained contains=arboErrorExpr,arboLookup,arboString,arboNumber,arboOperator
syn match arboErrorEnd /\S.*/ contained
syn match arboPath /\%([^ \t"$]\|\${\@!\|"\%([^"\\$]\|\\.\|\${\@!\)*"\)\+/ contained contains=arboString nextgroup=arboErrorEnd skipwhite
syn keyword arboTodo TODO FIXME XXX contained

" A name has a colour and its value is plain text, because arbo has no sign
" between them. `if` and `include` look like `#if` and `#include` in C. The other
" groups have no colour: they are here to find the errors.
hi def link arboName Type
hi def link arboKeyword PreProc
hi def link arboString String
hi def link arboEscape String
hi def link arboText String
hi def link arboComment Comment
hi def link arboTodo Todo
hi def link arboError Error
hi def link arboErrorEnd Error
hi def link arboErrorExpr Error
hi def link arboErrorString Error

let b:current_syntax = "arbo"

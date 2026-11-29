import fromImports from '#local';
import fromPackage from 'fixture-pkg';
import { value as feature } from 'fixture-pkg/features/a';
import { value as explicit } from './typed.js';
import { value as typed } from './stripped.mts';
import { value as queryA } from './url.mjs?a';
import { value as queryB } from './url.mjs?b';

console.log(fromImports, fromPackage, feature, explicit, typed, queryA, queryB);
console.log(import.meta.url, import.meta.filename, import.meta.dirname);

#!/usr/bin/env node
import process from 'node:process';
import { runCli } from './cli.js';

process.exit(runCli('decode', process.argv.slice(2)));

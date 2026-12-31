// node --test tests/waterbench_lab.test.mjs
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import test from "node:test";
import vm from "node:vm";

const html = readFileSync(new URL("../tools/waterbench-lab.html", import.meta.url), "utf8");
const source = html.split('<script id="workflow">')[1].split("</script>")[0];
const {buildPlan, defaults} = vm.runInNewContext(source + "\n;({buildPlan,defaults})");
const build = (mode, mask, overrides) => structuredClone(buildPlan(mode, mask, {...defaults,...overrides}));

test("Every assay subset shares a single sample, with timed images before draining", () => {
  for (let mask=1; mask<=7; mask++) {
    const steps = build("assay",mask);
    const selected = [0,1,2].filter(i=>mask & (1<<i));
    const feeds = steps.filter(s=>s.outputs.includes("Y2"));
    assert.equal(feeds.length,1);
    assert.deepEqual(feeds[0].after.levels,[5,5,5]);
    const doses = steps.flatMap(s=>s.outputs).filter(id=>id.startsWith("CH"));
    const expected = [2,0,1].filter(i=>selected.includes(i)).flatMap(i=>[["CH1","CH2"],["CH3","CH4","CH5"],["CH6","CH7"]][i]);
    assert.deepEqual(doses,expected);
    assert.deepEqual(steps.filter(s=>s.tag==="shake").map(s=>s.ms),mask&2?[10000]:[]);
    const shots = steps.filter(s=>s.photo);
    assert.equal(shots.length,selected.length);
    for (const i of selected) {
      const start = steps.find(s=>s.after.due[i]!==0);
      const shot = shots.find(s=>s.vial===i);
      assert.equal(start.after.due[i]-start.start-start.ms,[300000,120000,600000][i]);
      assert.ok(shot.start>=start.after.due[i]&&shot.start-start.after.due[i]<10000);
    }
    const drains = steps.filter(s=>s.stage===4&&s.outputs.length);
    assert.equal(drains[0].before.images,mask);
    assert.deepEqual(drains.flatMap(s=>s.outputs),[...selected.map(i=>"Y"+(i+3)),"Y7"]);
    assert.equal(steps.at(-1).after.dirty,7);
  }
});

test("Both rinse paths use two shared fills, independent drain tails and three checks", () => {
  for (const kind of ["full","rinse"]) for (let mask=1;mask<=7;mask++) {
    const steps = build(kind,mask,{water:3000,t0:1700,t1:850,t2:1700});
    assert.ok(steps.every(s=>!s.outputs.includes("Y1")&&(!s.outputs.includes("Y7")||s.outputs.length===1)));
    const rinse = steps.filter(s=>s.stage===5);
    assert.deepEqual(rinse.filter(s=>s.outputs.length).slice(0,4).map(s=>s.outputs),[["Y3"],["Y4"],["Y5"],["Y7"]]);
    const [first,second,...extra] = rinse.filter(s=>s.outputs.includes("Y6"));
    assert.deepEqual(extra,[]);
    assert.equal(second.start-first.start-first.ms,60000);
    assert.equal(first.ms,3000);
    assert.equal(second.ms,3000);
    assert.deepEqual(first.outputs,["Y6"]);
    assert.deepEqual(first.after.levels,[10,10,10]);
    assert.deepEqual(second.outputs,["Y3","Y4","Y5","Y6"]);
    assert.deepEqual(rinse.filter(s=>s.tag==="tail").map(s=>[s.ms,s.outputs]),
      [[850,["Y3","Y4","Y5"]],[850,["Y3","Y5"]]]);
    assert.deepEqual(rinse.at(-1).outputs,["Y7"]);
    const verify = steps.filter(s=>s.stage===6);
    assert.deepEqual(verify.map(s=>s.vial),[0,1,2]);
    assert.deepEqual(verify.map(s=>s.after.dirty),[7,7,0]);
    const last = steps.at(-1).after;
    assert.equal(last.water,60);
    assert.equal(last.sample,kind==="full"?15:0);
    assert.deepEqual(last.levels,[0,0,0]);
  }
});

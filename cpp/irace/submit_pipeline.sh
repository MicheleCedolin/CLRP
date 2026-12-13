#!/bin/bash
# SGE chain for ONE family:  15 irace jobs (one per tunable heuristic) -> apply_tuned -> tuned campaign (starts after all irace jobs); default campaign starts immediately.
#   irace/submit_pipeline.sh KIT FAMILY [OUT=$HOME/clrp_runs]        (EXPERIMENTS, TUNE_SCALE, ARM, SEEDS from the environment are passed on)
# Each job takes one node with 15 slots; the jobs of the chain are independent of other families (run P, B, T separately).
HERE=$(cd "$(dirname "$0")" && pwd); KIT=${1:?usage: submit_pipeline.sh KIT FAMILY [OUT]}; FAMILY=${2:?FAMILY P|B|T}; OUT=${3:-$HOME/clrp_runs}
export KIT FAMILY OUT; cd "$HERE/.." || exit 1
qsub -terse -N "CAMP_${FAMILY}_def" -v HPSET=default irace/run_campaign.sge | sed "s/^/default campaign job /"
ids=""
for d in "$HERE"/spaces/*/; do h=$(basename "$d"); [ -f "$d/NO_TUNING" ] && continue
  id=$(qsub -terse -N "IR_${FAMILY}_$h" -v HEUR=$h irace/run_irace.sge); ids="${ids:+$ids,}$id"; echo "irace $h job $id"; done
# apply_tuned.py is a login-node step (no cluster time needed): the tuned campaign job calls it first
cat > "$HERE/.tuned_$FAMILY.sh" <<EOS
#!/bin/bash
#\$ -S /bin/bash
#\$ -cwd
#\$ -V
#\$ -N CAMP_${FAMILY}_tun
#\$ -pe smp 15
#\$ -j y
#\$ -o campaign_sge_\$JOB_ID.log
cd "\${SGE_O_WORKDIR:-\$PWD}" || exit 1
python3 irace/apply_tuned.py --family $FAMILY --out irace/hp_tuned_$FAMILY.txt || exit 1
HPSET=tuned bash irace/run_campaign.sge
EOS
qsub -terse -hold_jid "$ids" -v HPSET=tuned "$HERE/.tuned_$FAMILY.sh" | sed "s/^/tuned campaign job /"
echo "after both campaigns:  clrp_report tuned $OUT/${FAMILY}_default/merged/merged_summary.csv $OUT/${FAMILY}_tuned/merged/merged_summary.csv --test irace/families/$FAMILY/instances_test.txt --train irace/families/$FAMILY/instances_train.txt --arm off"

"""Compile enemy actions, troops, skills, states, battle items and weapon attributes."""
import struct


def add_battles(db,out,ids=None):
    def ints(*values):
        return struct.pack(f'<{len(values)}i',*values)
    def fields(obj, keys):
        return [int(obj.findtext(k)) for k in keys.split()]
    def critical(obj):
        return int(obj.findtext('critical_hit_chance')) if obj.findtext('critical_hit')=='T' else 0
    for actor in db.iter('Actor'):
        out[70000+int(actor.get('id'))]=ints(critical(actor),int(actor.findtext('super_guard')=='T'))
    for item in db.iter('Item'):
        iid=int(item.get('id'))
        attrs=[i for i,v in enumerate(item.findtext('attribute_set','').split(),1) if v=='T']
        out[80000+iid]=ints(*fields(item,'hit critical_hit'),*attrs)
        states=[i for i,v in enumerate(item.findtext('state_set','').split(),1) if v=='T']
        out[85000+iid]=ints(
            int(item.findtext('type')),
            int(item.findtext('entire_party')=='T'),
            *fields(item,'recover_hp_rate recover_hp recover_sp_rate recover_sp'),
            int(item.findtext('ko_only')=='T'),
            int(item.findtext('skill_id')),
            int(item.findtext('switch_id')),
            int(item.findtext('occasion_battle')=='T'),
            len(states),*states)
    for attr in db.iter('Attribute'):
        out[90000+int(attr.get('id'))]=ints(*fields(attr,'type a_rate b_rate c_rate d_rate e_rate'))
    for skill in db.iter('Skill'):
        flags=0
        for bit,tag in enumerate(('affect_hp','affect_sp','affect_attack','affect_defense',
                                  'affect_spirit','affect_agility','absorb_damage','ignore_defense',
                                  'reverse_state_effect','occasion_battle')):
            if skill.findtext(tag)=='T':
                flags |= 1<<bit
        attrs=[i for i,v in enumerate(skill.findtext('attribute_effects','').split(),1) if v=='T']
        states=[i for i,v in enumerate(skill.findtext('state_effects','').split(),1) if v=='T']
        out[120000+int(skill.get('id'))]=ints(
            *fields(skill,'type sp_cost scope power physical_rate magical_rate variance hit'),
            flags,int(skill.findtext('switch_id')),len(attrs),len(states),*attrs,*states)
    for state in db.iter('State'):
        mask=0
        for bit,tag in enumerate(('affect_attack','affect_defense','affect_spirit','affect_agility',
                                  'reflect_magic','avoid_attacks')):
            if state.findtext(tag)=='T':
                mask |= 1<<bit
        out[130000+int(state.get('id'))]=ints(
            *fields(state,'type restriction a_rate b_rate c_rate d_rate e_rate hold_turn auto_release_prob release_by_damage affect_type'),
            mask,
            *fields(state,'hp_change_type hp_change_max hp_change_val sp_change_type sp_change_max sp_change_val'))
    for enemy in db.iter('Enemy'):
        eid=int(enemy.get('id'))
        ranks=list(map(int,enemy.findtext('attribute_ranks','').split()))
        sranks=list(map(int,enemy.findtext('state_ranks','').split()))
        out[105000+eid]=ints(len(sranks),*sranks)
        data=ints(*fields(enemy,'max_hp max_sp attack defense spirit agility exp gold drop_id drop_prob'),
                  critical(enemy),int(enemy.findtext('miss')=='T'),len(ranks),*ranks)
        for action in enemy.iter('EnemyAction'):
            data+=ints(*fields(action,'kind basic skill_id enemy_id condition_type condition_param1 condition_param2 switch_id rating'),
                       int(action.findtext('switch_on')=='T'),int(action.findtext('switch_on_id')),
                       int(action.findtext('switch_off')=='T'),int(action.findtext('switch_off_id')))
        out[100000+eid]=data
    for troop in db.iter('Troop'):
        tid=int(troop.get('id'))
        data=ints(len(list(troop.iter('EventCommand'))))
        for member in troop.iter('TroopMember'):
            data+=ints(*fields(member,'enemy_id x y'),int(member.findtext('invisible')=='T'))
        out[110000+tid]=data
        pdata=bytearray()
        for pg in troop.findall('.//TroopPage'):
            key=f"RPG_RT.Troop[{troop.get('id')}].TroopPage[{pg.get('id')}]"
            pid=ids.get(key,0) if ids else 0
            if not pid:
                continue
            cond=pg.find('.//TroopPageCondition')
            flags_node=cond.find('.//TroopPageCondition_Flags')
            fmask=0
            for bit,tag in enumerate(('switch_a','switch_b','variable','turn','fatigue','enemy_hp','actor_hp')):
                if flags_node.findtext(tag)=='T':
                    fmask |= 1<<bit
            pdata.extend(ints(
                pid,fmask,
                *fields(cond,'switch_a_id switch_b_id variable_id variable_value turn_a turn_b fatigue_min fatigue_max enemy_id enemy_hp_min enemy_hp_max actor_id actor_hp_min actor_hp_max')))
        if pdata:
            out[115000+tid]=bytes(pdata)
